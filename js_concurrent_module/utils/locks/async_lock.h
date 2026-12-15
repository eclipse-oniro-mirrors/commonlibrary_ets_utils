/*
 * Copyright (c) 2024 Huawei Device Co., Ltd.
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

#ifndef JS_CONCURRENT_MODULE_UTILS_LOCKS_ASYNC_LOCK_H
#define JS_CONCURRENT_MODULE_UTILS_LOCKS_ASYNC_LOCK_H

#include <list>
#include <string>
#include "common.h"
#include "lock_request.h"
#include "helper/error_helper.h"
#include "helper/napi_helper.h"
#include "helper/object_helper.h"

namespace Commonlibrary::Concurrent::LocksModule {

struct RequestCreationInfo {
    tid_t tid;
    std::string creationStacktrace;
};

struct AsyncLockIdentity {
    bool isAnonymous;
    uint32_t id;
    std::string name;
};

class AsyncLock {
public:
    explicit AsyncLock(const std::string &lockName);
    explicit AsyncLock(uint32_t lockId);
    ~AsyncLock() = default;

    napi_value LockAsync(napi_env env, napi_ref cb, LockMode mode, const LockOptions &options);
    void CleanUpLockRequestOnCompletion(LockRequest* lockRequest);
    bool CleanUpLockRequest(LockRequest *lockRequest);
    napi_status FillLockState(napi_env env, napi_value held, napi_value pending);
    void ProcessPendingLockRequest(napi_env env, LockRequest* syncLockRequest = nullptr);

    // Increment the reference counter
    uint32_t IncRefCount();
    // Decrement the reference counter. Deletion is deferred: the instance is
    // deleted only when the counter is 0 and no requests and no in-flight
    // native operations remain; callers must keep it protected (e.g. hold
    // AsyncLockManager::lockMutex) while using it after the counter reaches 0.
    uint32_t DecRefCount();
    bool IsReadyForDeletion();

    // Marks the start of a native operation that keeps using the lock across
    // an unlock/callback/re-lock window. The lock cannot be deleted while
    // such an operation is in flight.
    void EnterNativeOp();
    // Ends a native operation. Must be the last method ever called on the
    // instance: it deletes the lock when the last operation ends and the
    // lock is otherwise ready for deletion.
    void ExitNativeOp();

    // Release the callback and signal references owned by a request that was
    // never queued (early reject / invalid env path in LockAsync).
    void ReleaseRequestRefs(napi_env env, napi_ref cb, const LockOptions &options);

    // Must be called while holding asyncLockMutex_ (or before the instance
    // can be deleted, i.e. while lockMutex holders cannot free it).
    AsyncLockIdentity GetIdentity() const
    {
        return AsyncLockIdentity { anonymousLockId_ != 0, anonymousLockId_, lockName_ };
    }

    std::vector<RequestCreationInfo> GetSatisfiedRequestInfos();
    std::vector<RequestCreationInfo> GetPendingRequestInfos();

    std::string GetLockName() const
    {
        return lockName_;
    }
    uint32_t GetLockId() const
    {
        return anonymousLockId_;
    }

private:
    bool ReadyForDeletionUnsafe() const
    {
        return refCount_ == 0 && inflightOps_ == 0 && pendingList_.empty() && heldList_.empty();
    }

    bool CanAcquireLockUnsafe(LockMode mode);
    bool CanAcquireLock(LockMode mode);
    napi_value CreateLockInfo(napi_env env, const LockRequest *rq);
    template <bool isAsync>
    void ProcessLockRequest(napi_env env, LockRequest *lockRequest);
    void ProcessPendingLockRequestUnsafe(napi_env env, LockRequest* syncLockRequest = nullptr);

    std::list<LockRequest *> pendingList_ {};
    std::list<LockRequest *> heldList_ {};
    LockMode lockStatus_ = LOCK_MODE_UNLOCK;
    std::string lockName_ = "";    // "" for anonymous lock
    uint32_t anonymousLockId_ {};  // 0 for Non-anonymous lock
    std::mutex asyncLockMutex_;
    uint32_t refCount_ = 1;
    uint32_t inflightOps_ = 0;
};

}  // namespace Commonlibrary::Concurrent::LocksModule
#endif  // JS_CONCURRENT_MODULE_UTILS_LOCKS_ASYNC_LOCK_H
