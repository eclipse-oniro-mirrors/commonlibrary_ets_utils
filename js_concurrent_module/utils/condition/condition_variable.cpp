/*
 * Copyright (c) 2025 Huawei Device Co., Ltd.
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

#include <algorithm>
#include <cstdint>
#include <mutex>
#include <string>
#include "condition_variable.h"
#include "helper/napi_helper.h"
#include "tools/security_fault_reporter.h"

namespace Commonlibrary::Concurrent::Condition {

std::unordered_map<std::string, ConditionVariable *> ConditionVariable::condMap_;
std::mutex ConditionVariable::mapMtx_;

ConditionVariable::ConditionVariable()
{
    IncreaseRefCount();
}

ConditionVariable::ConditionVariable(const std::string &name) : name_(name), isNamed_(true)
{
    IncreaseRefCount();
}

ConditionVariable *ConditionVariable::FindOrCreateCondition(const std::string &name)
{
    std::lock_guard<std::mutex> mapLock(mapMtx_);
    ConditionVariable *cond {nullptr};
    if (condMap_.find(name) == condMap_.end()) {
        cond = new ConditionVariable(name);
        condMap_.emplace(name, cond);
    } else {
        cond = condMap_[name];
        cond->IncreaseRefCount();
    }
    return cond;
}

size_t ConditionVariable::GetConditionCount(const std::string &name)
{
    std::lock_guard<std::mutex> mapLock(mapMtx_);
    return condMap_.count(name);
}

ConditionVariable *ConditionVariable::GetCondition(const std::string &name)
{
    std::lock_guard<std::mutex> mapLock(mapMtx_);
    auto it = condMap_.find(name);
    return it == condMap_.end() ? nullptr : it->second;
}

void ConditionVariable::TryRemoveCondition()
{
    if (!isNamed_) {
        bool shouldDelete = false;
        {
            std::lock_guard<std::mutex> lock(mtx_);
            --refCount_;
            if (refCount_ == 0) {
                shouldDelete = true;
            }
        }
        if (shouldDelete) {
            delete this;
        }
        return;
    }

    bool shouldDelete = false;
    {
        std::lock_guard<std::mutex> mapLock(mapMtx_);
        std::lock_guard<std::mutex> lock(mtx_);
        --refCount_;
        if (refCount_ == 0) {
            auto it = condMap_.find(name_);
            if (it != condMap_.end() && it->second == this) {
                condMap_.erase(it);
            }
            shouldDelete = true;
        }
    }
    if (shouldDelete) {
        delete this;
    }
}

void ConditionVariable::AddTask(napi_env env, napi_deferred deferred, uint64_t timeout)
{
    ConditionTask *task = new ConditionTask(this, env, deferred, timeout);
    std::lock_guard<std::mutex> lock(mtx_);
    tasks_.emplace_back(task);
    ++refCount_;
}

void ConditionVariable::FinishTask(bool finishAll)
{
    std::lock_guard<std::mutex> lock(mtx_);
    while (!tasks_.empty()) {
        ConditionTask *task = tasks_.front();
        tasks_.pop_front();
        napi_status sendStatus = napi_send_event(
            task->GetEnv(),
            [cond = this, task]() {
                task->Finish(ConditionTaskFinishReason::NOTIFY);
                cond->TryRemoveCondition();
            },
            napi_eprio_immediate);
        if (sendStatus != napi_ok) {
            // The queued task can never be finished: report it instead of silently
            // leaking the pending reference.
            HILOG_ERROR("ConditionVariable:: napi_send_event failed, status: %{public}d",
                        static_cast<int>(sendStatus));
            ReportEtsUtilsIncompatibleEvent("ConditionVariable::FinishTask", "send-event-failed",
                                            static_cast<int32_t>(sendStatus));
        }
        if (!finishAll) {
            break;
        }
    }
}

void ConditionVariable::FindAndFinishTask(ConditionTask *task, ConditionTaskFinishReason reason)
{
    {
        std::lock_guard<std::mutex> lock(mtx_);
        auto it = std::find(tasks_.begin(), tasks_.end(), task);
        if (it == tasks_.end()) {
            return;
        }
        tasks_.erase(it);
    }
    task->Finish(reason);
    TryRemoveCondition();
}

uint32_t ConditionVariable::GetRefCount()
{
    std::lock_guard<std::mutex> lock(mtx_);
    return refCount_;
}

void ConditionVariable::IncreaseRefCount()
{
    std::lock_guard<std::mutex> lock(mtx_);
    ++refCount_;
}

void ConditionVariable::DecreaseRefCount()
{
    std::lock_guard<std::mutex> lock(mtx_);
    --refCount_;
}

}  // namespace Commonlibrary::Concurrent::Condition
