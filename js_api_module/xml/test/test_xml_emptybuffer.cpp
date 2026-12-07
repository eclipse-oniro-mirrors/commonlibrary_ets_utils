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

#include "native_module_xml.h"
#include "securec.h"

// Defined in test_xml.cpp; the parse options of the cases below mirror
// XmlPullParsertest001, which registers this callback as tokenValueCallbackFunction.
napi_value Method(napi_env env, napi_callback_info info);

/* @tc.name: XmlPullParserEmptyBuffer001
 * @tc.desc: Test XmlPullParser with a zero-length ArrayBuffer as the only argument
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, XmlPullParserEmptyBuffer001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    // A pending exception leaked by an earlier test would make napi_new_instance
    // return nullptr, so clear the engine state before running this case.
    napi_value exception = nullptr;
    napi_get_and_clear_last_exception(env, &exception);
    napi_value exports = nullptr;
    napi_create_object(env, &exports);
    OHOS::xml::XmlPullParserInit(env, exports);
    napi_value xmlPullParserClass = nullptr;
    napi_get_named_property(env, exports, "XmlPullParser", &xmlPullParserClass);

    napi_value args[1] = { nullptr }; // 1: number of arguments
    void *pBuffer = nullptr;
    // A zero-length ArrayBuffer has no backing store so data is nullptr; this is
    // the reproduction premise of the device SIGSEGV confirmed by the faultlog
    napi_create_arraybuffer(env, 0, &pBuffer, &args[0]); // 0: zero-length buffer
    ASSERT_EQ(pBuffer, nullptr);
    napi_value instance = nullptr;
    napi_new_instance(env, xmlPullParserClass, 1, args, &instance); // 1: number of arguments
    ASSERT_NE(instance, nullptr);

    napi_value funcResultValue = nullptr;
    napi_value testFunc = nullptr;
    napi_get_named_property(env, instance, "XmlPullParserError", &testFunc);
    napi_call_function(env, instance, testFunc, 0, nullptr, &funcResultValue);
    ASSERT_NE(funcResultValue, nullptr);
    std::string errStr = "";
    size_t errStrSize = 0;
    napi_get_value_string_utf8(env, funcResultValue, nullptr, 0, &errStrSize);
    errStr.reserve(errStrSize + 1);
    errStr.resize(errStrSize);
    napi_get_value_string_utf8(env, funcResultValue, errStr.data(), errStrSize + 1, &errStrSize);
    EXPECT_STREQ(errStr.c_str(), "");

    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    napi_value val;
    napi_get_boolean(env, true, &val);
    napi_set_named_property(env, obj, "supportDoctype", val);
    napi_set_named_property(env, obj, "ignoreNameSpace", val);
    std::string cbName = "Method";
    napi_create_function(env, cbName.c_str(), cbName.size(), Method, nullptr, &val);
    napi_set_named_property(env, obj, "tokenValueCallbackFunction", val);
    napi_get_named_property(env, instance, "parse", &testFunc);
    napi_call_function(env, instance, testFunc, 1, &obj, &funcResultValue);
    ASSERT_NE(funcResultValue, nullptr);
}

/* @tc.name: XmlPullParserEmptyBuffer002
 * @tc.desc: Test XmlPullParser with a zero-length ArrayBuffer and an encoding
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, XmlPullParserEmptyBuffer002, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    // A pending exception leaked by an earlier test would make napi_new_instance
    // return nullptr, so clear the engine state before running this case.
    napi_value exception = nullptr;
    napi_get_and_clear_last_exception(env, &exception);
    napi_value exports = nullptr;
    napi_create_object(env, &exports);
    OHOS::xml::XmlPullParserInit(env, exports);
    napi_value xmlPullParserClass = nullptr;
    napi_get_named_property(env, exports, "XmlPullParser", &xmlPullParserClass);

    napi_value args[2] = { nullptr }; // 2: number of arguments
    void *pBuffer = nullptr;
    // Before the fix the zero-length buffer left data nullptr, so this two-argument
    // branch was unreachable for an empty buffer and the native object stayed null
    napi_create_arraybuffer(env, 0, &pBuffer, &args[0]); // 0: zero-length buffer
    ASSERT_EQ(pBuffer, nullptr);
    std::string encoding = "utf-8";
    napi_create_string_utf8(env, encoding.c_str(), encoding.size(), &args[1]);
    napi_value instance = nullptr;
    napi_new_instance(env, xmlPullParserClass, 2, args, &instance); // 2: number of arguments
    ASSERT_NE(instance, nullptr);

    napi_value funcResultValue = nullptr;
    napi_value testFunc = nullptr;
    napi_get_named_property(env, instance, "XmlPullParserError", &testFunc);
    napi_call_function(env, instance, testFunc, 0, nullptr, &funcResultValue);
    ASSERT_NE(funcResultValue, nullptr);
    std::string errStr = "";
    size_t errStrSize = 0;
    napi_get_value_string_utf8(env, funcResultValue, nullptr, 0, &errStrSize);
    errStr.reserve(errStrSize + 1);
    errStr.resize(errStrSize);
    napi_get_value_string_utf8(env, funcResultValue, errStr.data(), errStrSize + 1, &errStrSize);
    EXPECT_STREQ(errStr.c_str(), "");
}

/* @tc.name: XmlPullParserEmptyBuffer003
 * @tc.desc: Test XmlPullParser with a zero-length DataView as the only argument
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, XmlPullParserEmptyBuffer003, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    // A pending exception leaked by an earlier test would make napi_new_instance
    // return nullptr, so clear the engine state before running this case.
    napi_value exception = nullptr;
    napi_get_and_clear_last_exception(env, &exception);
    napi_value exports = nullptr;
    napi_create_object(env, &exports);
    OHOS::xml::XmlPullParserInit(env, exports);
    napi_value xmlPullParserClass = nullptr;
    napi_get_named_property(env, exports, "XmlPullParser", &xmlPullParserClass);

    napi_value args[1] = { nullptr }; // 1: number of arguments
    void *pBuffer = nullptr;
    napi_value emptyBuffer = nullptr;
    napi_create_arraybuffer(env, 0, &pBuffer, &emptyBuffer); // 0: zero-length buffer
    ASSERT_EQ(pBuffer, nullptr);
    napi_create_dataview(env, 0, emptyBuffer, 0, &args[0]); // 0: zero length and offset
    napi_value instance = nullptr;
    napi_new_instance(env, xmlPullParserClass, 1, args, &instance); // 1: number of arguments
    ASSERT_NE(instance, nullptr);

    napi_value funcResultValue = nullptr;
    napi_value testFunc = nullptr;
    napi_get_named_property(env, instance, "XmlPullParserError", &testFunc);
    napi_call_function(env, instance, testFunc, 0, nullptr, &funcResultValue);
    ASSERT_NE(funcResultValue, nullptr);
    std::string errStr = "";
    size_t errStrSize = 0;
    napi_get_value_string_utf8(env, funcResultValue, nullptr, 0, &errStrSize);
    errStr.reserve(errStrSize + 1);
    errStr.resize(errStrSize);
    napi_get_value_string_utf8(env, funcResultValue, errStr.data(), errStrSize + 1, &errStrSize);
    EXPECT_STREQ(errStr.c_str(), "");

    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    napi_value val;
    napi_get_boolean(env, true, &val);
    napi_set_named_property(env, obj, "supportDoctype", val);
    napi_set_named_property(env, obj, "ignoreNameSpace", val);
    std::string cbName = "Method";
    napi_create_function(env, cbName.c_str(), cbName.size(), Method, nullptr, &val);
    napi_set_named_property(env, obj, "tokenValueCallbackFunction", val);
    napi_get_named_property(env, instance, "parse", &testFunc);
    napi_call_function(env, instance, testFunc, 1, &obj, &funcResultValue);
    ASSERT_NE(funcResultValue, nullptr);
}

/* @tc.name: XmlPullParserEmptyBuffer004
 * @tc.desc: Test XmlPullParser with a non-empty ArrayBuffer keeps the previous behavior
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, XmlPullParserEmptyBuffer004, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    // A pending exception leaked by an earlier test would make napi_new_instance
    // return nullptr, so clear the engine state before running this case.
    napi_value exception = nullptr;
    napi_get_and_clear_last_exception(env, &exception);
    napi_value exports = nullptr;
    napi_create_object(env, &exports);
    OHOS::xml::XmlPullParserInit(env, exports);
    napi_value xmlPullParserClass = nullptr;
    napi_get_named_property(env, exports, "XmlPullParser", &xmlPullParserClass);

    std::string strXml = "<a/>";
    napi_value args[1] = { nullptr }; // 1: number of arguments
    void *pBuffer = nullptr;
    size_t strLen = strXml.size();
    napi_create_arraybuffer(env, strLen, &pBuffer, &args[0]);
    memcpy_s(pBuffer, strLen, strXml.c_str(), strLen);
    napi_value instance = nullptr;
    napi_new_instance(env, xmlPullParserClass, 1, args, &instance); // 1: number of arguments
    ASSERT_NE(instance, nullptr);

    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    napi_value val;
    napi_get_boolean(env, true, &val);
    napi_set_named_property(env, obj, "supportDoctype", val);
    napi_set_named_property(env, obj, "ignoreNameSpace", val);
    std::string cbName = "Method";
    napi_create_function(env, cbName.c_str(), cbName.size(), Method, nullptr, &val);
    napi_set_named_property(env, obj, "tokenValueCallbackFunction", val);
    napi_value funcResultValue = nullptr;
    napi_value testFunc = nullptr;
    napi_get_named_property(env, instance, "parse", &testFunc);
    napi_call_function(env, instance, testFunc, 1, &obj, &funcResultValue);
    ASSERT_NE(funcResultValue, nullptr);

    napi_get_named_property(env, instance, "XmlPullParserError", &testFunc);
    napi_call_function(env, instance, testFunc, 0, nullptr, &funcResultValue);
    ASSERT_NE(funcResultValue, nullptr);
    std::string errStr = "";
    size_t errStrSize = 0;
    napi_get_value_string_utf8(env, funcResultValue, nullptr, 0, &errStrSize);
    errStr.reserve(errStrSize + 1);
    errStr.resize(errStrSize);
    napi_get_value_string_utf8(env, funcResultValue, errStr.data(), errStrSize + 1, &errStrSize);
    EXPECT_STREQ(errStr.c_str(), "");
}

/* @tc.name: XmlPullParserEmptyBuffer005
 * @tc.desc: Test XmlPullParserError result after parsing an empty document
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, XmlPullParserEmptyBuffer005, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    // A pending exception leaked by an earlier test would make napi_new_instance
    // return nullptr, so clear the engine state before running this case.
    napi_value exception = nullptr;
    napi_get_and_clear_last_exception(env, &exception);
    napi_value exports = nullptr;
    napi_create_object(env, &exports);
    OHOS::xml::XmlPullParserInit(env, exports);
    napi_value xmlPullParserClass = nullptr;
    napi_get_named_property(env, exports, "XmlPullParser", &xmlPullParserClass);

    napi_value args[1] = { nullptr }; // 1: number of arguments
    void *pBuffer = nullptr;
    napi_create_arraybuffer(env, 0, &pBuffer, &args[0]); // 0: zero-length buffer
    ASSERT_EQ(pBuffer, nullptr);
    napi_value instance = nullptr;
    napi_new_instance(env, xmlPullParserClass, 1, args, &instance); // 1: number of arguments
    ASSERT_NE(instance, nullptr);

    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    napi_value val;
    napi_get_boolean(env, true, &val);
    napi_set_named_property(env, obj, "supportDoctype", val);
    napi_set_named_property(env, obj, "ignoreNameSpace", val);
    std::string cbName = "Method";
    napi_create_function(env, cbName.c_str(), cbName.size(), Method, nullptr, &val);
    napi_set_named_property(env, obj, "tokenValueCallbackFunction", val);
    napi_value funcResultValue = nullptr;
    napi_value testFunc = nullptr;
    napi_get_named_property(env, instance, "parse", &testFunc);
    napi_call_function(env, instance, testFunc, 1, &obj, &funcResultValue);
    ASSERT_NE(funcResultValue, nullptr);
    // An empty document is not a parse error, so the error string stays empty.
    napi_get_named_property(env, instance, "XmlPullParserError", &testFunc);
    napi_call_function(env, instance, testFunc, 0, nullptr, &funcResultValue);
    ASSERT_NE(funcResultValue, nullptr);
    std::string errStr = "";
    size_t errStrSize = 0;
    napi_get_value_string_utf8(env, funcResultValue, nullptr, 0, &errStrSize);
    errStr.reserve(errStrSize + 1);
    errStr.resize(errStrSize);
    napi_get_value_string_utf8(env, funcResultValue, errStr.data(), errStrSize + 1, &errStrSize);
    EXPECT_STREQ(errStr.c_str(), "");
}

/* @tc.name: XmlPullParserEmptyBuffer006
 * @tc.desc: Test XmlPullParser with a zero-length DataView over a non-empty ArrayBuffer
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, XmlPullParserEmptyBuffer006, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    // A pending exception leaked by an earlier test would make napi_new_instance
    // return nullptr, so clear the engine state before running this case.
    napi_value exception = nullptr;
    napi_get_and_clear_last_exception(env, &exception);
    napi_value exports = nullptr;
    napi_create_object(env, &exports);
    OHOS::xml::XmlPullParserInit(env, exports);
    napi_value xmlPullParserClass = nullptr;
    napi_get_named_property(env, exports, "XmlPullParser", &xmlPullParserClass);

    napi_value args[1] = { nullptr }; // 1: number of arguments
    void *pBuffer = nullptr;
    napi_value nonEmptyBuffer = nullptr;
    std::string strXml = "<a/>";
    size_t strLen = strXml.size();
    napi_create_arraybuffer(env, strLen, &pBuffer, &nonEmptyBuffer);
    memcpy_s(pBuffer, strLen, strXml.c_str(), strLen);
    ASSERT_NE(pBuffer, nullptr);
    napi_create_dataview(env, 0, nonEmptyBuffer, 0, &args[0]); // 0: zero length and offset
    // The view keeps a non-null backing store with zero length, so the input lands on
    // the len == 0 side of the "data != nullptr && len != 0" guard in the constructor.
    size_t viewLen = 1; // 1: non-zero sentinel to prove the API overwrites it
    void *viewData = nullptr;
    napi_value viewArraybuffer = nullptr;
    size_t viewOffPos = 1; // 1: non-zero sentinel to prove the API overwrites it
    napi_get_dataview_info(env, args[0], &viewLen, &viewData, &viewArraybuffer, &viewOffPos);
    ASSERT_NE(viewData, nullptr);
    ASSERT_EQ(viewLen, 0);
    napi_value instance = nullptr;
    napi_new_instance(env, xmlPullParserClass, 1, args, &instance); // 1: number of arguments
    ASSERT_NE(instance, nullptr);

    napi_value funcResultValue = nullptr;
    napi_value testFunc = nullptr;
    napi_get_named_property(env, instance, "XmlPullParserError", &testFunc);
    napi_call_function(env, instance, testFunc, 0, nullptr, &funcResultValue);
    ASSERT_NE(funcResultValue, nullptr);
    std::string errStr = "";
    size_t errStrSize = 0;
    napi_get_value_string_utf8(env, funcResultValue, nullptr, 0, &errStrSize);
    errStr.reserve(errStrSize + 1);
    errStr.resize(errStrSize);
    napi_get_value_string_utf8(env, funcResultValue, errStr.data(), errStrSize + 1, &errStrSize);
    EXPECT_STREQ(errStr.c_str(), "");
}

/* @tc.name: XmlPullParserIllegalType001
 * @tc.desc: Test XmlPullParser constructor rejects a plain object argument
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, XmlPullParserIllegalType001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    // A pending exception leaked by an earlier test would make napi_new_instance
    // return nullptr, so clear the engine state before running this case.
    napi_value exception = nullptr;
    napi_get_and_clear_last_exception(env, &exception);
    napi_value exports = nullptr;
    napi_create_object(env, &exports);
    OHOS::xml::XmlPullParserInit(env, exports);
    napi_value xmlPullParserClass = nullptr;
    napi_get_named_property(env, exports, "XmlPullParser", &xmlPullParserClass);

    napi_value args[1] = { nullptr }; // 1: number of arguments
    napi_create_object(env, &args[0]);
    napi_value instance = nullptr;
    napi_new_instance(env, xmlPullParserClass, 1, args, &instance); // 1: number of arguments
    ASSERT_EQ(instance, nullptr);
    exception = nullptr;
    napi_get_and_clear_last_exception(env, &exception);
    ASSERT_NE(exception, nullptr);
    napi_value msgValue = nullptr;
    napi_get_named_property(env, exception, "message", &msgValue);
    ASSERT_NE(msgValue, nullptr);
    std::string errStr = "";
    size_t errStrSize = 0;
    napi_get_value_string_utf8(env, msgValue, nullptr, 0, &errStrSize);
    errStr.reserve(errStrSize + 1);
    errStr.resize(errStrSize);
    napi_get_value_string_utf8(env, msgValue, errStr.data(), errStrSize + 1, &errStrSize);
    // The expected text mirrors the napi_throw_error message in native_module_xml.cpp;
    // a wording change there must be mirrored here as well.
    EXPECT_STREQ(errStr.c_str(),
        "Parameter error. Param[0] type mismatch. Expected: ArrayBuffer or DataView, "
        "Actual: mismatched type. The type of Parameter must be ArrayBuffer or DataView.");
}

/* @tc.name: XmlPullParserIllegalType002
 * @tc.desc: Test XmlPullParser constructor rejects a string argument
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, XmlPullParserIllegalType002, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    // A pending exception leaked by an earlier test would make napi_new_instance
    // return nullptr, so clear the engine state before running this case.
    napi_value exception = nullptr;
    napi_get_and_clear_last_exception(env, &exception);
    napi_value exports = nullptr;
    napi_create_object(env, &exports);
    OHOS::xml::XmlPullParserInit(env, exports);
    napi_value xmlPullParserClass = nullptr;
    napi_get_named_property(env, exports, "XmlPullParser", &xmlPullParserClass);

    napi_value args[1] = { nullptr }; // 1: number of arguments
    std::string strArg = "not a buffer";
    napi_create_string_utf8(env, strArg.c_str(), strArg.size(), &args[0]);
    napi_value instance = nullptr;
    napi_new_instance(env, xmlPullParserClass, 1, args, &instance); // 1: number of arguments
    ASSERT_EQ(instance, nullptr);
    exception = nullptr;
    napi_get_and_clear_last_exception(env, &exception);
    ASSERT_NE(exception, nullptr);
    napi_value msgValue = nullptr;
    napi_get_named_property(env, exception, "message", &msgValue);
    ASSERT_NE(msgValue, nullptr);
    std::string errStr = "";
    size_t errStrSize = 0;
    napi_get_value_string_utf8(env, msgValue, nullptr, 0, &errStrSize);
    errStr.reserve(errStrSize + 1);
    errStr.resize(errStrSize);
    napi_get_value_string_utf8(env, msgValue, errStr.data(), errStrSize + 1, &errStrSize);
    // NAPI_ASSERT prefixes the message with the stringized assertion, so the full
    // text differs from the macro's literal message argument.
    EXPECT_STREQ(errStr.c_str(),
        "assertion (valuetype == napi_object) failed: "
        "Wrong argument type: DataView or ArrayBuffer expected.");
}
