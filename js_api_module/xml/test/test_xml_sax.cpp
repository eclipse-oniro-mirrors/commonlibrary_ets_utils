/*
 * Copyright (c) 2026 Huawei Device Co., Ltd.
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include "test.h"
#include "test_xml_sax.h"

#include <cstring>
#include <memory>

using namespace OHOS::xml;

// Fail only the selected submission on the test thread. Other calls use the real NAPI queue.
enum class SaxFailure { NONE, RESOURCE_NAME, REFERENCE, QUEUE };
static thread_local SaxFailure g_saxFailure = SaxFailure::NONE;

// Linker labels implement --wrap without reserving C++ identifiers.
extern "C" decltype(napi_reference_ref) RealNapiReferenceRef asm("__real_napi_reference_ref");
extern "C" decltype(napi_reference_ref) WrapNapiReferenceRef asm("__wrap_napi_reference_ref");
extern "C" napi_status WrapNapiReferenceRef(napi_env env, napi_ref ref, uint32_t* count)
{
    if (g_saxFailure == SaxFailure::REFERENCE) {
        g_saxFailure = SaxFailure::NONE;
        return napi_generic_failure;
    }
    return RealNapiReferenceRef(env, ref, count);
}

extern "C" decltype(napi_create_string_utf8) RealNapiCreateStringUtf8 asm("__real_napi_create_string_utf8");
extern "C" decltype(napi_create_string_utf8) WrapNapiCreateStringUtf8 asm("__wrap_napi_create_string_utf8");
extern "C" napi_status WrapNapiCreateStringUtf8(napi_env env, const char* str, size_t length, napi_value* result)
{
    if (g_saxFailure == SaxFailure::RESOURCE_NAME && length == NAPI_AUTO_LENGTH && str != nullptr &&
        std::strcmp(str, "XmlSAXParser::Parse") == 0) {
        g_saxFailure = SaxFailure::NONE;
        return napi_generic_failure;
    }
    return RealNapiCreateStringUtf8(env, str, length, result);
}

extern "C" decltype(napi_queue_async_work_with_qos) RealQueueWork asm("__real_napi_queue_async_work_with_qos");
extern "C" decltype(napi_queue_async_work_with_qos) WrapQueueWork asm("__wrap_napi_queue_async_work_with_qos");
extern "C" napi_status WrapQueueWork(napi_env env, napi_async_work work, napi_qos_t qos)
{
    if (g_saxFailure == SaxFailure::QUEUE) {
        g_saxFailure = SaxFailure::NONE;
        return napi_generic_failure;
    }
    return RealQueueWork(env, work, qos);
}

namespace {
napi_value RecordSaxRejection(napi_env env, napi_callback_info info)
{
    void* data = nullptr;
    size_t argc = 1;
    napi_value reason = nullptr;
    if (napi_get_cb_info(env, info, &argc, &reason, nullptr, &data) == napi_ok && data != nullptr) {
        char message[256] = {};
        if (napi_get_value_string_utf8(env, reason, message, sizeof(message), nullptr) == napi_ok) {
            *static_cast<std::string*>(data) = message;
        }
    }
    return nullptr;
}

napi_value CountSaxCall(napi_env env, napi_callback_info info)
{
    void* data = nullptr;
    if (napi_get_cb_info(env, info, nullptr, nullptr, nullptr, &data) == napi_ok && data != nullptr) {
        ++(*static_cast<int*>(data));
    }
    return nullptr;
}

napi_value MakeSaxCountingHandler(napi_env env, int& count)
{
    napi_value handler = nullptr;
    napi_value callback = nullptr;
    napi_create_object(env, &handler);
    napi_create_function(env, nullptr, 0, CountSaxCall, &count, &callback);
    for (const char* name : {"startDocument", "startElement", "characters", "endElement", "endDocument"}) {
        napi_set_named_property(env, handler, name, callback);
    }
    return handler;
}

void ObserveSaxPromise(napi_env env, napi_value promise, const char* method, napi_callback fn, void* data)
{
    ASSERT_NE(promise, nullptr);
    napi_value observer = nullptr;
    napi_value callback = nullptr;
    napi_value result = nullptr;
    ASSERT_EQ(napi_get_named_property(env, promise, method, &observer), napi_ok);
    ASSERT_EQ(napi_create_function(env, nullptr, 0, fn, data, &callback), napi_ok);
    ASSERT_EQ(napi_call_function(env, promise, observer, 1, &callback, &result), napi_ok);
}

void QueueOwnedSaxWork(napi_env env, AsyncParseWorkData* work, napi_callback observer, void* result,
    const char* method)
{
    auto* parser = work->parser;
    napi_value promise = XmlSAXParserTestHelper::CreateWorkPromise(env, work);
    ASSERT_NE(work->asyncWork, nullptr);
    ASSERT_NO_FATAL_FAILURE(ObserveSaxPromise(env, promise, method, observer, result));
    ASSERT_EQ(napi_reference_ref(env, parser->ref_, &parser->refCount_), napi_ok);
    work->isOwned = true;
    XmlSAXParserTestHelper::QueueWorkData(*parser, work);
}

void QueueOwnedSaxWork(napi_env env, AsyncParseWorkData* work, int& fulfilled)
{
    QueueOwnedSaxWork(env, work, CountSaxCall, &fulfilled, "then");
}

void QueueRejectedSaxWork(napi_env env, AsyncParseWorkData* work, std::string& reason)
{
    QueueOwnedSaxWork(env, work, RecordSaxRejection, &reason, "catch");
}

void ExpectSaxSubmissionFailure(napi_env env, XmlSAXParser& parser, SaxFailure failure, const char* expected)
{
    napi_value handler = nullptr;
    ASSERT_EQ(napi_create_object(env, &handler), napi_ok);
    g_saxFailure = failure;
    napi_value promise = parser.Parse(env, handler, "<root/>", true);
    EXPECT_EQ(g_saxFailure, SaxFailure::NONE);
    g_saxFailure = SaxFailure::NONE;
    std::string reason;
    ObserveSaxPromise(env, promise, "catch", RecordSaxRejection, &reason);
    reinterpret_cast<ArkNativeEngine*>(env)->Loop(LOOP_NOWAIT);
    EXPECT_EQ(reason, expected);
    EXPECT_EQ(XmlSAXParserTestHelper::GetQueuedWorkCount(parser), 0U);
    EXPECT_TRUE(XmlSAXParserTestHelper::IsCleanedUp(parser));
    EXPECT_EQ(parser.refCount_, 0U);
}
} // namespace

/* @tc.name: XmlSAXParserCleanupTest019
 * @tc.desc: Each owned chunk fulfills once and releases its reference in either reporting order.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, XmlSAXParserCleanupTest019, testing::ext::TestSize.Level0)
{
    RunInNapiTestEnv([](napi_env env) {
        using Helper = XmlSAXParserTestHelper;
        std::unique_ptr<XmlSAXParser> parser(Helper::NewParser(env));
        Helper::SetCallbacks(*parser, Helper::NewEmptyCallbacks(env));
        ASSERT_TRUE(Helper::InitParserContextForTest(*parser));
        auto* engine = reinterpret_cast<ArkNativeEngine*>(env);
        std::vector<int> fulfilled(3, 0);
        auto* first = Helper::NewWorkData(parser.get(), "<root>", false);
        auto* middle = Helper::NewWorkData(parser.get(), "<child/>", false);
        auto* last = Helper::NewWorkData(parser.get(), "</root>", true);
        ASSERT_NO_FATAL_FAILURE(QueueOwnedSaxWork(env, first, fulfilled[0]));
        ASSERT_NO_FATAL_FAILURE(QueueOwnedSaxWork(env, middle, fulfilled[1]));
        ASSERT_NO_FATAL_FAILURE(QueueOwnedSaxWork(env, last, fulfilled[2]));

        // The other workers return while the first worker owns the queue.
        Helper::InvokeCompleteParse(env, napi_ok, middle);
        Helper::InvokeCompleteParse(env, napi_ok, last);
        engine->Loop(LOOP_NOWAIT);
        ASSERT_EQ(fulfilled, (std::vector<int>{0, 0, 0}));
        ASSERT_EQ(parser->refCount_, 4U); // Session plus all three chunks.
        ASSERT_EQ(Helper::GetPendingSettlementCount(*parser), 0U);

        Helper::InvokeExecuteParse(env, first);
        ASSERT_FALSE(Helper::GetHasParseError(*parser));
        ASSERT_EQ(Helper::GetPendingSettlementCount(*parser), 2U);
        ASSERT_EQ(parser->refCount_, 4U);
        engine->Loop(LOOP_NOWAIT);
        EXPECT_EQ(fulfilled, (std::vector<int>{0, 1, 1}));
        EXPECT_EQ(Helper::GetPendingSettlementCount(*parser), 0U);
        EXPECT_TRUE(Helper::IsCleanedUp(*parser));
        EXPECT_EQ(parser->refCount_, 1U); // Only the first completion is outstanding.

        Helper::InvokeCompleteParse(env, napi_ok, first);
        EXPECT_EQ(parser->refCount_, 0U);
        EXPECT_EQ(Helper::GetPendingSettlementCount(*parser), 0U);
        engine->Loop(LOOP_NOWAIT);
        EXPECT_EQ(fulfilled, (std::vector<int>{1, 1, 1}));
    });
}

/* @tc.name: XmlSAXParserCleanupTest020
 * @tc.desc: Failed setup, session reacquisition and queue submission leave no work or reference behind.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, XmlSAXParserCleanupTest020, testing::ext::TestSize.Level0)
{
    RunInNapiTestEnv([](napi_env env) {
        std::unique_ptr<XmlSAXParser> parser(XmlSAXParserTestHelper::NewParser(env));
        ExpectSaxSubmissionFailure(env, *parser, SaxFailure::RESOURCE_NAME, "Failed to create async work");
        ExpectSaxSubmissionFailure(env, *parser, SaxFailure::REFERENCE, "Failed to reference the parser");
        ExpectSaxSubmissionFailure(env, *parser, SaxFailure::QUEUE, "Failed to queue async work");
        // A fresh parser already holds the session reference. Only the work reference can fail here.
        std::unique_ptr<XmlSAXParser> fresh(XmlSAXParserTestHelper::NewParser(env));
        ExpectSaxSubmissionFailure(env, *fresh, SaxFailure::REFERENCE, "Failed to reference the parser");
    });
}

/* @tc.name: XmlSAXParserCleanupTest021
 * @tc.desc: Withdrawing a queued middle chunk preserves its neighbours and their references.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, XmlSAXParserCleanupTest021, testing::ext::TestSize.Level0)
{
    RunInNapiTestEnv([](napi_env env) {
        using Helper = XmlSAXParserTestHelper;
        std::unique_ptr<XmlSAXParser> parser(Helper::NewParser(env));
        Helper::SetCallbacks(*parser, Helper::NewEmptyCallbacks(env));
        ASSERT_TRUE(Helper::InitParserContextForTest(*parser));
        auto* first = Helper::NewWorkData(parser.get(), "<root>", false);
        auto* middle = Helper::NewWorkData(parser.get(), "<bad>", false);
        auto* last = Helper::NewWorkData(parser.get(), "</root>", true);
        int opened = 0;
        int closed = 0;
        std::string reason;
        ASSERT_NO_FATAL_FAILURE(QueueOwnedSaxWork(env, first, opened));
        ASSERT_NO_FATAL_FAILURE(QueueRejectedSaxWork(env, middle, reason));
        ASSERT_NO_FATAL_FAILURE(QueueOwnedSaxWork(env, last, closed));
        Helper::InvokeCompleteParse(env, napi_cancelled, middle);
        ASSERT_EQ(Helper::GetQueuedWorkCount(*parser), 2U);
        ASSERT_TRUE(Helper::HasParserContext(*parser));
        EXPECT_EQ(parser->refCount_, 3U);
        Helper::InvokeExecuteParse(env, first);
        Helper::InvokeCompleteParse(env, napi_ok, first);
        Helper::InvokeCompleteParse(env, napi_ok, last);
        reinterpret_cast<ArkNativeEngine*>(env)->Loop(LOOP_NOWAIT);
        EXPECT_EQ(reason, "XML parsing failed: async work was cancelled");
        EXPECT_EQ(opened, 1);
        EXPECT_EQ(closed, 1);
        EXPECT_TRUE(Helper::IsCleanedUp(*parser));
        EXPECT_EQ(parser->refCount_, 0U);
    });
}

/* @tc.name: XmlSAXParserCleanupTest022
 * @tc.desc: Cancellation after dequeue waits for the worker before settling on the JS thread.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, XmlSAXParserCleanupTest022, testing::ext::TestSize.Level0)
{
    RunInNapiTestEnv([](napi_env env) {
        using Helper = XmlSAXParserTestHelper;
        std::unique_ptr<XmlSAXParser> parser(Helper::NewParser(env));
        ASSERT_TRUE(Helper::InitParserContextForTest(*parser));
        auto* work = Helper::NewWorkData(parser.get(), "<root/>", true);
        std::string reason;
        ASSERT_NO_FATAL_FAILURE(QueueRejectedSaxWork(env, work, reason));
        Helper::SetIsExecuting(*parser, true);
        ASSERT_EQ(Helper::TakeQueuedWork(*parser), work);
        Helper::InvokeCompleteParse(env, napi_cancelled, work);
        EXPECT_EQ(parser->refCount_, 2U);
        EXPECT_EQ(Helper::GetPendingSettlementCount(*parser), 0U);
        Helper::InvokeParseChunk(*parser, work);
        ASSERT_EQ(Helper::GetPendingSettlementCount(*parser), 1U);
        Helper::InvokeTryCleanup(*parser);
        EXPECT_TRUE(Helper::HasParserContext(*parser));
        Helper::SetIsExecuting(*parser, false);
        reinterpret_cast<ArkNativeEngine*>(env)->Loop(LOOP_NOWAIT);
        EXPECT_EQ(reason, "XML parsing failed: async work was cancelled");
        EXPECT_EQ(Helper::GetPendingSettlementCount(*parser), 0U);
        EXPECT_TRUE(Helper::IsCleanedUp(*parser));
        EXPECT_EQ(parser->refCount_, 0U);
    });
}

/* @tc.name: XmlSAXParserCleanupTest023
 * @tc.desc: Cancellation overrides a completed parse even when the session has already been cleaned up.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, XmlSAXParserCleanupTest023, testing::ext::TestSize.Level0)
{
    RunInNapiTestEnv([](napi_env env) {
        using Helper = XmlSAXParserTestHelper;
        std::unique_ptr<XmlSAXParser> parser(Helper::NewParser(env));
        Helper::SetCallbacks(*parser, Helper::NewEmptyCallbacks(env));
        ASSERT_TRUE(Helper::InitParserContextForTest(*parser));
        auto* work = Helper::NewWorkData(parser.get(), "<root/>", true);
        std::string reason;
        ASSERT_NO_FATAL_FAILURE(QueueRejectedSaxWork(env, work, reason));
        Helper::InvokeExecuteParse(env, work);
        Helper::DispatchCallbacks(*parser);
        ASSERT_TRUE(Helper::IsCleanedUp(*parser));
        EXPECT_EQ(parser->refCount_, 1U);
        Helper::InvokeCompleteParse(env, napi_cancelled, work);
        reinterpret_cast<ArkNativeEngine*>(env)->Loop(LOOP_NOWAIT);
        EXPECT_EQ(reason, "XML parsing failed: async work was cancelled");
        EXPECT_EQ(parser->refCount_, 0U);
    });
}

/* @tc.name: XmlSAXParserCleanupTest024
 * @tc.desc: An invalid document rejects its promise and the parser can start a new session.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, XmlSAXParserCleanupTest024, testing::ext::TestSize.Level0)
{
    RunInNapiTestEnv([](napi_env env) {
        using Helper = XmlSAXParserTestHelper;
        std::unique_ptr<XmlSAXParser> parser(Helper::NewParser(env));
        uv_loop_t* loop = nullptr;
        ASSERT_EQ(napi_get_uv_event_loop(env, &loop), napi_ok);
        auto drain = [loop, env, &parser]() {
            PumpSaxLoop(loop, [&parser]() { return parser->refCount_ == 0 && Helper::IsCleanedUp(*parser); });
            reinterpret_cast<ArkNativeEngine*>(env)->Loop(LOOP_NOWAIT);
            EXPECT_TRUE(Helper::IsCleanedUp(*parser));
            EXPECT_EQ(parser->refCount_, 0U);
        };

        napi_value handler = nullptr;
        ASSERT_EQ(napi_create_object(env, &handler), napi_ok);
        std::string reason;
        napi_value failed = parser->Parse(env, handler, "<a>text</b>", false);
        ObserveSaxPromise(env, failed, "catch", RecordSaxRejection, &reason);
        drain();
        EXPECT_EQ(reason.find("XML parsing failed"), 0U);
        EXPECT_TRUE(Helper::GetHasParseError(*parser));

        int events = 0;
        int fulfilled = 0;
        const char* xml = "<p:root xmlns:p='urn:test' p:key='value' id='1'>text</p:root>";
        napi_value next = parser->Parse(env, MakeSaxCountingHandler(env, events), xml, true);
        ObserveSaxPromise(env, next, "then", CountSaxCall, &fulfilled);
        EXPECT_EQ(parser->refCount_, 2U);
        drain();
        EXPECT_FALSE(Helper::GetHasParseError(*parser));
        EXPECT_EQ(fulfilled, 1);
        EXPECT_EQ(events, 5);
    });
}

/* @tc.name: XmlSAXParserCleanupTest025
 * @tc.desc: Late work on a closed context is rejected and stale events do not invoke released callbacks.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, XmlSAXParserCleanupTest025, testing::ext::TestSize.Level0)
{
    RunInNapiTestEnv([](napi_env env) {
        using Helper = XmlSAXParserTestHelper;
        std::unique_ptr<XmlSAXParser> parser(Helper::NewParser(env));
        int events = 0;
        Helper::SetupCallbacksFromHandler(*parser, env, MakeSaxCountingHandler(env, events));
        ASSERT_TRUE(Helper::InitParserContextForTest(*parser));
        Helper::SetParseFlags(*parser, true, true);
        Helper::InvokeTryCleanup(*parser);
        ASSERT_TRUE(Helper::IsCleanedUp(*parser));

        Helper::PushPendingCallback(*parser, 1);
        Helper::DispatchCallbacks(*parser);
        EXPECT_EQ(events, 0);
        EXPECT_EQ(Helper::GetPendingCallbackCount(*parser), 0U);
        std::unique_ptr<AsyncParseWorkData> work(Helper::NewWorkData(parser.get(), "<root/>", true));
        Helper::InvokeParseChunk(*parser, work.get());
        EXPECT_EQ(work->error, "XML parsing failed: parser is closed");
        EXPECT_TRUE(Helper::GetHasParseError(*parser));
        EXPECT_EQ(parser->refCount_, 0U);
    });
}
