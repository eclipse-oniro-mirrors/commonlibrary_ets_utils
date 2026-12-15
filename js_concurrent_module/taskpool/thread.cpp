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

#if defined(ENABLE_TASKPOOL_FFRT)
#include "ffrt_inner.h"
#include "c/executor_task.h"
#endif
#include "task_manager.h"

namespace Commonlibrary::Concurrent::TaskPoolModule {
Thread::Thread() : tid_() {}

#ifdef ENABLE_ETS_UTILS_STACKSIZE_LOW
static constexpr uint64_t STACK_SIZE = 1 * 512 * 1024;
#else
static constexpr uint64_t STACK_SIZE = 8 * 1024 * 1024;
#endif

bool Thread::Start()
{
    if (TaskManager::GetInstance().EnableFfrt()) {
#if defined(ENABLE_TASKPOOL_FFRT)
        ffrt::task_attr task_attr;
        (void)ffrt_task_attr_init(&task_attr);
        ffrt_task_attr_set_name(&task_attr, "OS_TaskWorker");
        ffrt_task_attr_set_qos(&task_attr, ffrt_qos_user_initiated);
        ffrt_task_attr_set_local(&task_attr, true);
        ffrt_task_attr_set_stack_size(&task_attr, STACK_SIZE);
        auto task = [this]() {
            Thread* thread = reinterpret_cast<Thread*>(this);
            thread->Run();
        };
        ffrt::submit(task, {}, {}, task_attr);
#endif
        // FFRT submit does not report scheduling failures, treat it as started.
        return true;
    } else {
        // The worker thread deletes itself at the end of ExecuteInThread, nobody can join it:
        // detach it here so the non-FFRT path does not leak joinable thread resources. Keep the
        // thread id local: writing back into this->tid_ would race with the thread deleting
        // the Thread object before uv_thread_create returns.
        uv_thread_t tid = 0;
        int ret = uv_thread_create(&tid, [](void* arg) {
            Thread* thread = reinterpret_cast<Thread*>(arg);
            // Detach through the virtual wrapper before Run() is entered: the
            // base performs the real single detach, subclasses only observe it.
            thread->DetachSelf();
#if defined IOS_PLATFORM || defined MAC_PLATFORM
            pthread_setname_np("OS_TaskWorker");
#else
            pthread_setname_np(pthread_self(), "OS_TaskWorker");
#endif
            thread->Run();
        }, this);
#ifdef WINDOWS_PLATFORM
        if (ret == 0) {
            // On Windows uv_thread_t wraps a _beginthreadex handle that nobody joins;
            // closing it here pairs the creation while the thread itself keeps running.
            uv_thread_detach(&tid);
        }
#endif
        // Returns true when the thread was successfully started.
        return ret == 0;
    }
}

int Thread::DetachSelf()
{
#ifndef WINDOWS_PLATFORM
    return pthread_detach(pthread_self());
#else
    return 0; // on Windows the creator closes the handle via uv_thread_detach in Start
#endif
}
}  // namespace Commonlibrary::Concurrent::TaskPoolModule