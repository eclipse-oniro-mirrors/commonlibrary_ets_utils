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

#include "js_xml_sax.h"
#include "securec.h"
#include <memory>

namespace OHOS::xml {

// SAXCallbackRefs destructor implementation
SAXCallbackRefs::~SAXCallbackRefs()
{
    if (env != nullptr) {
        if (startDocumentRef != nullptr) {
            napi_delete_reference(env, startDocumentRef);
            startDocumentRef = nullptr;
        }
        if (endDocumentRef != nullptr) {
            napi_delete_reference(env, endDocumentRef);
            endDocumentRef = nullptr;
        }
        if (startElementRef != nullptr) {
            napi_delete_reference(env, startElementRef);
            startElementRef = nullptr;
        }
        if (endElementRef != nullptr) {
            napi_delete_reference(env, endElementRef);
            endElementRef = nullptr;
        }
        if (charactersRef != nullptr) {
            napi_delete_reference(env, charactersRef);
            charactersRef = nullptr;
        }
    }
}

XmlSAXParser::XmlSAXParser(napi_env env)
    : parserCtxt_(nullptr), callbacks_(nullptr), isInitialized_(false)
{
    asyncHandle = new uv_async_t;
    asyncHandle->data = this;
    uv_loop_t* loop = nullptr;
    napi_get_uv_event_loop(env, &loop);
    uv_async_init(loop, asyncHandle, AsyncCallback);
    env_ = env;
}

XmlSAXParser::~XmlSAXParser()
{
    if (asyncHandle != nullptr) {
        if (!uv_is_closing(reinterpret_cast<uv_handle_t*>(asyncHandle))) {
            uv_close(reinterpret_cast<uv_handle_t*>(asyncHandle), CleanupWorkDataOnClose);
        }
    }
    Cleanup();
    napi_delete_reference(env_, ref_);
}

void XmlSAXParser::Cleanup()
{
    if (parserCtxt_ != nullptr) {
        xmlFreeParserCtxt(parserCtxt_);
        parserCtxt_ = nullptr;
    }

    if (callbacks_ != nullptr) {
        delete callbacks_;
        callbacks_ = nullptr;
    }

    // Chunks that are still queued need the parser context, so TryCleanup only gets here once the
    // queue is empty. It can only be non-empty on the destructor path; the works are deleted there
    // so that they are not leaked.
    std::queue<AsyncParseWorkData*> tmpQueue;
    {
        std::lock_guard<std::mutex> lock(dataQueueMutex_);
        std::swap(workDataQueue_, tmpQueue);
    }

    while (!tmpQueue.empty()) {
        AsyncParseWorkData* workData = tmpQueue.front();
        tmpQueue.pop();
        if (workData != nullptr) {
            delete workData;
        }
    }

    isInitialized_ = false;
    if (hasSessionRef_) {
        hasSessionRef_ = false;
        if (ref_ != nullptr) {
            napi_reference_unref(env_, ref_, &refCount_);
        }
    }
}

bool XmlSAXParser::InitParserContext()
{
    if (isInitialized_) {
        return true;
    }

    isParseComplete_.store(false, std::memory_order_release);
    endDocumentHandled_.store(false, std::memory_order_release);
    hasParseError_.store(false, std::memory_order_release);

    // Create SAX2 handler structure with namespace support
    static xmlSAXHandler saxHandler = {0};
    saxHandler.initialized = XML_SAX2_MAGIC;
    saxHandler.startDocument = StartDocumentCallback;
    saxHandler.endDocument = EndDocumentCallback;
    saxHandler.startElementNs = StartElementNsCallback;
    saxHandler.endElementNs = EndElementNsCallback;
    saxHandler.characters = CharactersCallback;

    // Create push parser context
    parserCtxt_ = xmlCreatePushParserCtxt(&saxHandler, this, nullptr, 0, nullptr);
    if (parserCtxt_ == nullptr) {
        error_ = "Failed to create XML parser context";
        HILOG_ERROR("XmlSAXParser: %{public}s", error_.c_str());
        return false;
    }

    // The reference keeps the JS object, and with it the parser, alive for the session. The first
    // session uses the strong reference created together with ref_ (napi_wrap_s); every later
    // session takes a new one, because Cleanup released the previous one.
    if (!hasSessionRef_) {
        uint32_t refCount = 0;
        if (napi_reference_ref(env_, ref_, &refCount) != napi_ok) {
            xmlFreeParserCtxt(parserCtxt_);
            parserCtxt_ = nullptr;
            error_ = "Failed to reference the parser";
            HILOG_ERROR("XmlSAXParser: %{public}s", error_.c_str());
            return false;
        }
        refCount_ = refCount;
        hasSessionRef_ = true;
    }

    isInitialized_ = true;
    return true;
}

std::string XmlSAXParser::GetError() const
{
    return error_;
}

void XmlSAXParser::ExtractCallback(napi_env env, napi_value handler,
                                   const char* propertyName, napi_ref& callbackRef)
{
    napi_value callback = nullptr;
    napi_status status = napi_get_named_property(env, handler, propertyName, &callback);
    if (status != napi_ok) {
        callbackRef = nullptr;
        return;
    }
    // A property that is not a function means the handler does not provide this callback.
    napi_valuetype callbackType = napi_undefined;
    if (napi_typeof(env, callback, &callbackType) != napi_ok || callbackType != napi_function) {
        callbackRef = nullptr;
        return;
    }
    napi_create_reference(env, callback, 1, &callbackRef);
}

bool XmlSAXParser::ExtractCallbacks(napi_env env, napi_value handler, SAXCallbackRefs& callbacks)
{
    if (handler == nullptr) {
        error_ = "Handler object is null";
        return false;
    }

    callbacks.env = env;
    ExtractCallback(env, handler, "startDocument", callbacks.startDocumentRef);
    ExtractCallback(env, handler, "endDocument", callbacks.endDocumentRef);
    ExtractCallback(env, handler, "startElement", callbacks.startElementRef);
    ExtractCallback(env, handler, "endElement", callbacks.endElementRef);
    ExtractCallback(env, handler, "characters", callbacks.charactersRef);

    return true;
}

napi_value XmlSAXParser::Parse(napi_env env, napi_value handler,
                               const std::string& chunk, bool isFinal)
{
    napi_value promise = nullptr;
    napi_deferred deferred = nullptr;
    napi_create_promise(env, &deferred, &promise);

    if (callbacks_ == nullptr) {
        callbacks_ = new SAXCallbackRefs();
        if (!ExtractCallbacks(env, handler, *callbacks_)) {
            delete callbacks_;
            callbacks_ = nullptr;
            HILOG_ERROR("XmlSAXParser::Parse: Failed to extract callbacks: %{public}s", error_.c_str());
            napi_value error = nullptr;
            napi_create_string_utf8(env, error_.c_str(), error_.length(), &error);
            napi_reject_deferred(env, deferred, error);
            return promise;
        }
    }

    if (!InitParserContext()) {
        HILOG_ERROR("XmlSAXParser::Parse: Failed to initialize parser");
        napi_value error = nullptr;
        napi_create_string_utf8(env, error_.c_str(), error_.length(), &error);
        napi_reject_deferred(env, deferred, error);
        Cleanup();
        return promise;
    }

    ChunkData chunkData;
    chunkData.chunk = chunk;
    chunkData.isFinal = isFinal;
    chunkData.deferred = deferred;
    ProcessChunkQueue(chunkData);
    
    return promise;
}

std::map<std::string, std::string> XmlSAXParser::ConvertSAX2Attributes(const xmlChar** attrs, int attributeSize)
{
    std::map<std::string, std::string> attrMap;

    // SAX2 attribute format: each attribute takes 5 elements:
    // [0] localname, [1] prefix, [2] namespace URI, [3] value start, [4] value end
    for (int i = 0; i < attributeSize; i++) {
        int offset = i * XML_SAX2_ATTR_ELEMENT_COUNT;
        const xmlChar* localname = attrs[offset + XML_SAX2_ATTR_LOCALNAME_OFFSET];
        const xmlChar* prefix = attrs[offset + XML_SAX2_ATTR_PREFIX_OFFSET];
        const xmlChar* valueStart = attrs[offset + XML_SAX2_ATTR_VALUE_START_OFFSET];
        const xmlChar* valueEnd = attrs[offset + XML_SAX2_ATTR_VALUE_END_OFFSET];
        
        if (localname != nullptr && valueStart != nullptr && valueEnd != nullptr) {
            // Build the full attribute name (with prefix if present)
            std::string attrName;
            const char* localnameStr = reinterpret_cast<const char*>(localname);

            if (prefix != nullptr && *prefix != 0) {
                const char* prefixStr = reinterpret_cast<const char*>(prefix);
                attrName = prefixStr;
                attrName += ":";
                attrName += localnameStr;
            } else {
                attrName = localnameStr;
            }

            // Extract value using start and end pointers
            const char* valueStartStr = reinterpret_cast<const char*>(valueStart);
            const char* valueEndStr = reinterpret_cast<const char*>(valueEnd);
            std::string value(valueStartStr, valueEndStr - valueStartStr);
            
            attrMap[attrName] = value;
        }
    }

    return attrMap;
}

napi_value XmlSAXParser::CreateAttributesMap(napi_env env, const std::map<std::string, std::string>& attrMap)
{
    napi_value attributesMap = nullptr;
    napi_value global = nullptr;
    napi_value mapConstructor = nullptr;
    napi_get_global(env, &global);
    napi_get_named_property(env, global, "Map", &mapConstructor);
    napi_new_instance(env, mapConstructor, 0, nullptr, &attributesMap);

    napi_value setMethod = nullptr;
    napi_get_named_property(env, attributesMap, "set", &setMethod);

    for (const auto& [key, value] : attrMap) {
        napi_value keyStr = nullptr;
        napi_value valueStr = nullptr;
        napi_create_string_utf8(env, key.c_str(), key.length(), &keyStr);
        napi_create_string_utf8(env, value.c_str(), value.length(), &valueStr);

        napi_value setArgs[2] = {keyStr, valueStr};
        napi_value setResult = nullptr;
        napi_call_function(env, attributesMap, setMethod, XML_NAPI_ATTR_TWO, setArgs, &setResult);
    }

    return attributesMap;
}

void XmlSAXParser::RejectDeferred(napi_env env, napi_deferred deferred, const char* message)
{
    napi_value error = nullptr;
    napi_create_string_utf8(env, message, NAPI_AUTO_LENGTH, &error);
    napi_reject_deferred(env, deferred, error);
}

void XmlSAXParser::ProcessChunkQueue(ChunkData chunkData)
{
    napi_env env = callbacks_->env;
    napi_deferred deferred = chunkData.deferred;

    auto* workData = new (std::nothrow) AsyncParseWorkData();
    if (workData == nullptr) {
        FailSubmission(env, deferred, "Failed to allocate async work");
        return;
    }
    workData->parser = this;
    workData->chunk = std::move(chunkData.chunk);
    workData->isFinal = chunkData.isFinal;
    workData->deferred = deferred;
    workData->isOwned = true;

    napi_value resourceName = nullptr;
    napi_status status = napi_create_string_utf8(env, "XmlSAXParser::Parse", NAPI_AUTO_LENGTH, &resourceName);
    if (status == napi_ok) {
        status = napi_create_async_work(env, nullptr, resourceName, ExecuteParse, CompleteParse, workData,
                                        &workData->asyncWork);
    }
    if (status != napi_ok) {
        delete workData;
        FailSubmission(env, deferred, "Failed to create async work");
        return;
    }

    // The work keeps the JS object, and with it the parser, alive until the work has been settled.
    // The reference is taken before the work is published, so that no thread can reach the work
    // data through a parser that could be collected already.
    uint32_t refCount = 0;
    if (napi_reference_ref(env, ref_, &refCount) != napi_ok) {
        napi_delete_async_work(env, workData->asyncWork);
        delete workData;
        FailSubmission(env, deferred, "Failed to reference the parser");
        return;
    }
    refCount_ = refCount;

    {
        std::lock_guard<std::mutex> lock(dataQueueMutex_);
        // ExecuteParse takes the same lock, so only successfully submitted chunks become visible.
        status = napi_queue_async_work_with_qos(env, workData->asyncWork, napi_qos_user_initiated);
        if (status == napi_ok) {
            workDataQueue_.push(workData);
            return;
        }
    }

    napi_delete_async_work(env, workData->asyncWork);
    delete workData;
    FailSubmission(env, deferred, "Failed to queue async work");
    ReleaseWorkRef(env);
}

void XmlSAXParser::ExecuteParse(napi_env env, void* data)
{
    AsyncParseWorkData* workData = static_cast<AsyncParseWorkData*>(data);
    XmlSAXParser* parser = workData->parser;

    std::unique_lock<std::mutex> lock(parser->dataQueueMutex_);
    if (parser->isExecuting_.load(std::memory_order_relaxed)) {
        // The active worker will also parse this chunk.
        return;
    }
    parser->isExecuting_.store(true, std::memory_order_relaxed);
    while (!parser->workDataQueue_.empty()) {
        std::queue<AsyncParseWorkData*> tmpQueue;
        std::swap(parser->workDataQueue_, tmpQueue);
        lock.unlock();
        while (!tmpQueue.empty()) {
            AsyncParseWorkData* current = tmpQueue.front();
            tmpQueue.pop();
            parser->ParseChunk(current);
        }
        lock.lock();
    }
    // Keep the queue locked between observing it empty and handing off to the next worker.
    parser->isExecuting_.store(false, std::memory_order_release);
}

void XmlSAXParser::ParseChunk(AsyncParseWorkData* workData)
{
    if (workData->isCancelled_.load(std::memory_order_acquire)) {
        // The execute callback of a cancelled work does not run; the chunk is reached here by the
        // thread that parses another work of the same parser.
        workData->error = "XML parsing failed: async work was cancelled";
        hasParseError_.store(true, std::memory_order_release);
    } else if (parserCtxt_ == nullptr) {
        workData->error = "XML parsing failed: parser is closed";
        hasParseError_.store(true, std::memory_order_release);
        HILOG_ERROR("XmlSAXParser::ParseChunk: %{public}s", workData->error.c_str());
    } else {
        int parseResult = xmlParseChunk(parserCtxt_, workData->chunk.c_str(),
                                        static_cast<int>(workData->chunk.length()),
                                        workData->isFinal ? 1 : 0);
        if (workData->isFinal) {
            isParseComplete_.store(true, std::memory_order_release);
        }
        if (parseResult != 0) {
            hasParseError_.store(true, std::memory_order_release);
            workData->error = "XML parsing failed";
            if (parserCtxt_->lastError.message != nullptr) {
                workData->error += ": ";
                workData->error += parserCtxt_->lastError.message;
            }
            HILOG_ERROR("XmlSAXParser::ParseChunk: %{public}s", workData->error.c_str());
        }
    }

    if (!workData->isOwned) {
        // The caller keeps the ownership of the work data and settles it in CompleteParse.
        return;
    }
    // Report the parsing party. The work data stays alive until both parties have reported.
    if (workData->pendingParties_.fetch_sub(1, std::memory_order_acq_rel) != 1) {
        // The complete callback of this work has not run yet; it settles the work.
        return;
    }
    // The complete callback has run already, so the work is settled by the JS thread.
    {
        std::lock_guard<std::mutex> lock(settleMutex_);
        worksToSettle_.push_back(workData);
    }
    uv_async_send(asyncHandle);
}

bool XmlSAXParser::HandleParseError(napi_env env, AsyncParseWorkData* workData)
{
    if (workData->error.empty()) {
        return false;
    }

    napi_value error = nullptr;
    napi_create_string_utf8(env, workData->error.c_str(), workData->error.length(), &error);
    napi_reject_deferred(env, workData->deferred, error);
    return true;
}

bool XmlSAXParser::HandleParseSuccess(napi_env env, AsyncParseWorkData* workData)
{
    napi_value result = nullptr;
    napi_get_undefined(env, &result);
    napi_resolve_deferred(env, workData->deferred, result);
    return workData->isFinal;
}

void XmlSAXParser::CleanupWorkDataOnClose(uv_handle_t* handle)
{
    if (handle != nullptr) {
        delete handle;
    }
}

void XmlSAXParser::SettleWork(napi_env env, AsyncParseWorkData* workData)
{
    // A cancelled work is rejected whatever its chunk's parse result: the cancel flag may have been
    // set after the parsing thread had parsed the chunk already. Settlement only runs on the JS
    // thread, after the parsing thread has stopped using the work data.
    if (workData->isOwned && workData->isCancelled_.load(std::memory_order_acquire)) {
        workData->error = "XML parsing failed: async work was cancelled";
    }
    if (!HandleParseError(env, workData)) {
        HandleParseSuccess(env, workData);
    }
}

void XmlSAXParser::ReleaseWorkRef(napi_env env)
{
    napi_reference_unref(env, ref_, &refCount_);
}

void XmlSAXParser::FailSubmission(napi_env env, napi_deferred deferred, const char* message)
{
    HILOG_ERROR("XmlSAXParser::ProcessChunkQueue: %{public}s", message);
    RejectDeferred(env, deferred, message);
    // The chunk is lost, so the stream cannot continue. The session reference and the parser
    // context are released by the cleanup as soon as nothing is parsed or waiting any more.
    hasParseError_.store(true, std::memory_order_release);
    TryCleanup();
}

bool XmlSAXParser::WithdrawQueuedWork(std::queue<AsyncParseWorkData*>& queue, AsyncParseWorkData* workData)
{
    std::queue<AsyncParseWorkData*> remaining;
    bool found = false;
    while (!queue.empty()) {
        AsyncParseWorkData* current = queue.front();
        queue.pop();
        if (current == workData) {
            found = true;
        } else {
            remaining.push(current);
        }
    }
    queue.swap(remaining);
    return found;
}

void XmlSAXParser::CompleteParse(napi_env env, napi_status status, void* data)
{
    AsyncParseWorkData* workData = static_cast<AsyncParseWorkData*>(data);
    XmlSAXParser* parser = workData->parser;
    napi_async_work asyncWork = workData->asyncWork;

    if (!workData->isOwned) {
        // The caller keeps the ownership of the work data.
        napi_delete_async_work(env, asyncWork);
        parser->SettleWork(env, workData);
        parser->TryCleanup();
        return;
    }

    napi_delete_async_work(env, asyncWork);

    if (status != napi_ok) {
        workData->isCancelled_.store(true, std::memory_order_release);
        // The execute callback of a cancelled work does not run. If its chunk is still waiting in
        // the queue, no thread has taken it for parsing: withdraw the chunk and settle it now.
        bool withdrawn = false;
        {
            std::lock_guard<std::mutex> lock(parser->dataQueueMutex_);
            withdrawn = WithdrawQueuedWork(parser->workDataQueue_, workData);
        }
        if (withdrawn) {
            workData->error = "XML parsing failed: async work was cancelled";
            parser->hasParseError_.store(true, std::memory_order_release);
            parser->SettleWork(env, workData);
            delete workData;
            parser->TryCleanup();
            parser->ReleaseWorkRef(env);
            return;
        }
    }

    // Report the complete party; see AsyncParseWorkData::pendingParties_.
    if (workData->pendingParties_.fetch_sub(1, std::memory_order_acq_rel) != 1) {
        // The chunk has not been parsed yet. The thread that parses it reports the other party in
        // ParseChunk and moves the work to worksToSettle_, where ProcessCallbackQueue settles it.
        return;
    }
    parser->SettleWork(env, workData);
    delete workData;
    parser->TryCleanup();
    parser->ReleaseWorkRef(env);
}

void XmlSAXParser::AsyncCallback(uv_async_t* handle)
{
    XmlSAXParser* parser = static_cast<XmlSAXParser*>(handle->data);
    parser->ProcessCallbackQueue();
}

void XmlSAXParser::QueueCallback(const SAXCallbackData& callbackData)
{
    {
        std::lock_guard<std::mutex> lock(callbackQueueMutex_);
        callbackQueue_.push(callbackData);
    }
    uv_async_send(asyncHandle);
}

void XmlSAXParser::ProcessCallbackQueue()
{
    napi_env env = env_;
    napi_handle_scope scope = nullptr;
    napi_open_handle_scope(env, &scope);

    std::queue<SAXCallbackData> tmpQueue;
    {
        std::lock_guard<std::mutex> lock(callbackQueueMutex_);
        std::swap(callbackQueue_, tmpQueue);
    }

    while (!tmpQueue.empty()) {
        SAXCallbackData callbackData = tmpQueue.front();
        tmpQueue.pop();
        CallJSCallbackFromData(env, callbackData);
    }

    // Works whose chunk was parsed after their complete callback had already run. The async handle
    // is shared with the SAX events, so a single send delivers both. The async work of each of them
    // was deleted by its complete callback already.
    std::vector<AsyncParseWorkData*> works;
    {
        std::lock_guard<std::mutex> lock(settleMutex_);
        works.swap(worksToSettle_);
    }
    for (AsyncParseWorkData* workData : works) {
        SettleWork(env, workData);
        // Keep the last work reference until all accesses to the parser have finished.
        if (workData != works.back()) {
            ReleaseWorkRef(env);
        }
        delete workData;
    }

    TryCleanup();
    napi_close_handle_scope(env, scope);
    if (!works.empty()) {
        ReleaseWorkRef(env);
    }
}

napi_value XmlSAXParser::CreateStringValue(napi_env env, const std::string& str)
{
    napi_value value = nullptr;
    if (!str.empty()) {
        napi_create_string_utf8(env, str.c_str(), str.length(), &value);
    } else {
        napi_get_undefined(env, &value);
    }
    return value;
}

void XmlSAXParser::PrepareElementArgs(napi_env env, const SAXCallbackData& callbackData,
                                      std::vector<napi_value>& args, bool includeAttributes)
{
    napi_value nameValue = CreateStringValue(env, callbackData.name);
    napi_value uriValue = CreateStringValue(env, callbackData.namespaceURI);
    napi_value qnameValue = CreateStringValue(env, callbackData.qname);
    
    args.push_back(nameValue);
    args.push_back(uriValue);
    args.push_back(qnameValue);
    
    if (includeAttributes) {
        napi_value attributesMap = CreateAttributesMap(env, callbackData.attributes);
        args.push_back(attributesMap);
    }
}

void XmlSAXParser::CallStartDocumentCallback(napi_env env)
{
    napi_value callback = nullptr;
    napi_get_reference_value(env, callbacks_->startDocumentRef, &callback);
    
    napi_value global = nullptr;
    napi_get_global(env, &global);
    
    napi_value result = nullptr;
    napi_call_function(env, global, callback, 0, nullptr, &result);
}

void XmlSAXParser::CallEndDocumentCallback(napi_env env)
{
    napi_value callback = nullptr;
    napi_get_reference_value(env, callbacks_->endDocumentRef, &callback);

    napi_value global = nullptr;
    napi_get_global(env, &global);

    napi_value result = nullptr;
    napi_call_function(env, global, callback, 0, nullptr, &result);

    endDocumentHandled_.store(true, std::memory_order_release);
    TryCleanup();
}

void XmlSAXParser::CallStartElementCallback(napi_env env, const SAXCallbackData& callbackData)
{
    std::vector<napi_value> args;
    PrepareElementArgs(env, callbackData, args, true);
    
    napi_value callback = nullptr;
    napi_get_reference_value(env, callbacks_->startElementRef, &callback);
    
    napi_value global = nullptr;
    napi_get_global(env, &global);
    
    napi_value result = nullptr;
    napi_call_function(env, global, callback, args.size(), args.data(), &result);
}

void XmlSAXParser::CallEndElementCallback(napi_env env, const SAXCallbackData& callbackData)
{
    std::vector<napi_value> args;
    PrepareElementArgs(env, callbackData, args, false);
    
    napi_value callback = nullptr;
    napi_get_reference_value(env, callbacks_->endElementRef, &callback);
    
    napi_value global = nullptr;
    napi_get_global(env, &global);
    
    napi_value result = nullptr;
    napi_call_function(env, global, callback, args.size(), args.data(), &result);
}

void XmlSAXParser::CallCharactersCallback(napi_env env, const SAXCallbackData& callbackData)
{
    napi_value contentValue = CreateStringValue(env, callbackData.content);
    
    napi_value callback = nullptr;
    napi_get_reference_value(env, callbacks_->charactersRef, &callback);
    
    napi_value global = nullptr;
    napi_get_global(env, &global);
    
    napi_value args[1] = {contentValue};
    napi_value result = nullptr;
    napi_call_function(env, global, callback, 1, args, &result);
}

void XmlSAXParser::CallJSCallbackFromData(napi_env env, const SAXCallbackData& callbackData)
{
    // SAX events queued before the cleanup and dispatched after it have no callbacks any more.
    if (callbacks_ == nullptr) {
        return;
    }
    switch (callbackData.type) {
        case SAXCallbackType::START_DOCUMENT:
            if (callbacks_->startDocumentRef != nullptr) {
                CallStartDocumentCallback(env);
            }
            break;
            
        case SAXCallbackType::END_DOCUMENT:
            if (callbacks_->endDocumentRef != nullptr) {
                CallEndDocumentCallback(env);
            }
            break;
            
        case SAXCallbackType::START_ELEMENT:
            if (callbacks_->startElementRef != nullptr) {
                CallStartElementCallback(env, callbackData);
            }
            break;
            
        case SAXCallbackType::END_ELEMENT:
            if (callbacks_->endElementRef != nullptr) {
                CallEndElementCallback(env, callbackData);
            }
            break;
            
        case SAXCallbackType::CHARACTERS:
            if (callbacks_->charactersRef != nullptr) {
                CallCharactersCallback(env, callbackData);
            }
            break;
    }
}

void XmlSAXParser::StartDocumentCallback(void* userData)
{
    auto* parser = static_cast<XmlSAXParser*>(userData);
    SAXCallbackData callbackData;
    callbackData.type = SAXCallbackType::START_DOCUMENT;
    parser->QueueCallback(callbackData);
}

void XmlSAXParser::EndDocumentCallback(void* userData)
{
    auto* parser = static_cast<XmlSAXParser*>(userData);
    SAXCallbackData callbackData;
    callbackData.type = SAXCallbackType::END_DOCUMENT;
    parser->QueueCallback(callbackData);
}

void XmlSAXParser::StartElementNsCallback(void* userData, const xmlChar* localname,
                                          const xmlChar* prefix, const xmlChar* URI,
                                          int namespaceSize, const xmlChar** namespaces,
                                          int attributeSize, int defaultedSize,
                                          const xmlChar** attributes)
{
    auto* parser = static_cast<XmlSAXParser*>(userData);
    
    SAXCallbackData callbackData;
    callbackData.type = SAXCallbackType::START_ELEMENT;
    
    if (localname != nullptr) {
        callbackData.name = reinterpret_cast<const char*>(localname);
    }
    
    if (URI != nullptr) {
        callbackData.namespaceURI = reinterpret_cast<const char*>(URI);
    }
    
    if (prefix != nullptr && *prefix != 0) {
        std::string prefixStr = reinterpret_cast<const char*>(prefix);
        std::string localnameStr = reinterpret_cast<const char*>(localname);
        callbackData.qname = prefixStr + ":" + localnameStr;
    }
    
    if (attributes != nullptr && attributeSize > 0) {
        callbackData.attributes = parser->ConvertSAX2Attributes(attributes, attributeSize);
    }
    
    parser->QueueCallback(callbackData);
}

void XmlSAXParser::EndElementNsCallback(void* userData, const xmlChar* localname,
                                        const xmlChar* prefix, const xmlChar* URI)
{
    auto* parser = static_cast<XmlSAXParser*>(userData);
    
    SAXCallbackData callbackData;
    callbackData.type = SAXCallbackType::END_ELEMENT;
    
    if (localname != nullptr) {
        callbackData.name = reinterpret_cast<const char*>(localname);
    }
    
    if (URI != nullptr) {
        callbackData.namespaceURI = reinterpret_cast<const char*>(URI);
    }
    
    if (prefix != nullptr && *prefix != 0) {
        std::string prefixStr = reinterpret_cast<const char*>(prefix);
        std::string localnameStr = reinterpret_cast<const char*>(localname);
        callbackData.qname = prefixStr + ":" + localnameStr;
    }
    
    parser->QueueCallback(callbackData);
}

void XmlSAXParser::CharactersCallback(void* userData, const xmlChar* ch, int len)
{
    auto* parser = static_cast<XmlSAXParser*>(userData);
    
    SAXCallbackData callbackData;
    callbackData.type = SAXCallbackType::CHARACTERS;
    
    if (ch != nullptr && len > 0) {
        callbackData.content = std::string(reinterpret_cast<const char*>(ch), len);
    }
    
    parser->QueueCallback(callbackData);
}

void XmlSAXParser::TryCleanup()
{
    std::lock_guard<std::mutex> lock(cleanupMutex_);
    // Gate 0: no thread is parsing chunks. isExecuting_ is read under dataQueueMutex_, the mutex
    // in which the parsing thread takes and gives back its role, so the parser context cannot be
    // released while xmlParseChunk runs.
    {
        std::lock_guard<std::mutex> lock(dataQueueMutex_);
        if (isExecuting_.load(std::memory_order_acquire)) {
            return;
        }
        // Chunks that are queued but not parsed yet still need the parser context.
        if (!workDataQueue_.empty()) {
            return;
        }
    }

    // Gate 1: the parse session must be finished - either the final chunk was
    // parsed or a parse error ended the session.
    if (!isParseComplete_.load(std::memory_order_acquire) &&
        !hasParseError_.load(std::memory_order_acquire)) {
        return;
    }

    // Gate 2: when an endDocument handler is registered and the session ended
    // without a parse error, wait for the END_DOCUMENT JS callback. On error
    // the remaining queued events (including a possible endDocument emitted by libxm12's
    // error/terminate path) must still be dispatched, so only gate on the queue being empty.
    bool needEndDocument = (callbacks_ != nullptr && callbacks_->endDocumentRef != nullptr);
    if (!hasParseError_.load(std::memory_order_acquire) && needEndDocument &&
        !endDocumentHandled_.load(std::memory_order_acquire)) {
        return;
    }
    // Gate 3: never clean up while SAX events are still waiting to be
    // dispatched to JS - clearing the parser here would drop them (and
    // deleting callbacks_ first would turn ProcessCallbackQueue into a UAF).
    {
        std::lock_guard<std::mutex> clock(callbackQueueMutex_);
        if (!callbackQueue_.empty()) {
            return;
        }
    }
    if (parserCtxt_ == nullptr && callbacks_ == nullptr) {
        return;
    }
    Cleanup();
}
} // namespace OHOS::xml
