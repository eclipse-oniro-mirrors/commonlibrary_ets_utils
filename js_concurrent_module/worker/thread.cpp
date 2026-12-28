/*
 * Copyright (c) 2022 Huawei Device Co., Ltd.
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

#include "thread.h"

namespace Commonlibrary::Concurrent::WorkerModule {
Thread::Thread() : tId_() {}

Thread::~Thread()
{
    JoinOrDetach();
}

void Thread::JoinOrDetach()
{
    uv_thread_t tid;
    {
        std::lock_guard<std::mutex> lock(startMutex_);
        if (!started_) {
            return;
        }
        started_ = false;
        tid = tId_;
    }
    uv_thread_t self = uv_thread_self();
    if (uv_thread_equal(&self, &tid)) {
        uv_thread_detach(&tid);
    } else {
        uv_thread_join(&tid);
    }
}

bool Thread::Start()
{
    std::lock_guard<std::mutex> lock(startMutex_);
    if (started_) {
        return true;
    }
    int ret = uv_thread_create(&tId_, [](void* arg) {
        Thread* thread = reinterpret_cast<Thread*>(arg);
        thread->Run();
    }, this);
    if (ret == 0) {
        started_ = true;
    }
    // Returns true when the thread was successfully started (false reports the
    // creation failure so the caller can roll the worker startup back).
    return ret == 0;
}
}  // namespace Commonlibrary::Concurrent::WorkerModule