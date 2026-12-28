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

#include "js_childprocess.h"

#include <csignal>
#include <cerrno>
#include <cstdint>
#include <map>
#include <poll.h>
#include <uv.h>
#include <unistd.h>
#include <sys/wait.h>
#include "securec.h"
#include "tools/log.h"

#ifdef LINUX_PLATFORM
// fdsan is an OHOS libc extension; on the linux host fall back to plain
// close() and make tag exchange a no-op.
static inline void fdsan_exchange_owner_tag(int fd, uint64_t, uint64_t)
{
    (void)fd;
}
static inline void fdsan_close_with_tag(int fd, uint64_t)
{
    close(fd);
}
#endif

namespace OHOS::JsSysModule::Process {
    constexpr int MAXSIZE = 1024;
    constexpr int TIME_EXCHANGE = 1000;
    constexpr int POLL_TIMEOUT_MS = 100;
    std::map<std::string, int> g_signalsMap = {
        {"SIGHUP", 1},
        {"SIGINT", 2},
        {"SIGQUIT", 3},
        {"SIGILL", 4},
        {"SIGTRAP", 5},
        {"SIGABRT", 6},
        {"SIGBUS", 7},
        {"SIGFPE", 8},
        {"SIGKILL", 9},
        {"SIGUSR1", 10},
        {"SIGSEGV", 11},
        {"SIGUSR2", 12},
        {"SIGPIPE", 13},
        {"SIGALRM", 14},
        {"SIGTERM", 15},
        {"SIGSTKFLT", 16},
        {"SIGCHLD", 17},
        {"SIGCONT", 18},
        {"SIGSTOP", 19},
        {"SIGTSTP", 20},
        {"SIGTTIN", 21},
        {"SIGTTOU", 22},
        {"SIGURG", 23},
        {"SIGXCPU", 24},
        {"SIGXFSZ", 25},
        {"SIGVTALRM", 26},
        {"SIGPROF", 27},
        {"SIGWINCH", 28},
        {"SIGIO", 29},
        {"SIGPWR", 30},
        {"SIGSYS", 31}
    };

    void ChildProcess::CloseFd(int& fd)
    {
        if (fd < 0) {
            return;
        }
    #ifndef CROSS_PLATFORM
        fdsan_close_with_tag(fd, LOG_DOMAIN);
    #else
        close(fd);
    #endif
        fd = -1;
    }

    int ChildProcess::CreatePipes()
    {
        if (pipe(stdOutFd_) < 0) {
            HILOG_ERROR("ChildProcess:: pipe1 failed %{public}d", errno);
            stdOutFd_[0] = -1;
            stdOutFd_[1] = -1;
            return -1;
        }
    #ifndef CROSS_PLATFORM
        fdsan_exchange_owner_tag(stdOutFd_[0], 0, LOG_DOMAIN);
        fdsan_exchange_owner_tag(stdOutFd_[1], 0, LOG_DOMAIN);
    #endif
        if (pipe(stdErrFd_) < 0) {
            HILOG_ERROR("ChildProcess:: pipe2 failed %{public}d", errno);
            stdErrFd_[0] = -1;
            stdErrFd_[1] = -1;
            CloseFd(stdOutFd_[0]);
            CloseFd(stdOutFd_[1]);
            return -1;
        }
    #ifndef CROSS_PLATFORM
        fdsan_exchange_owner_tag(stdErrFd_[0], 0, LOG_DOMAIN);
        fdsan_exchange_owner_tag(stdErrFd_[1], 0, LOG_DOMAIN);
    #endif
        return 0;
    }

    void ChildProcess::ExecChild(const std::string& command)
    {
    #ifndef CROSS_PLATFORM
        fdsan_close_with_tag(stdErrFd_[0], LOG_DOMAIN);
        stdErrFd_[0] = -1;
        fdsan_close_with_tag(stdOutFd_[0], LOG_DOMAIN);
        stdOutFd_[0] = -1;
    #else
        close(stdErrFd_[0]);
        close(stdOutFd_[0]);
    #endif
        dup2(stdOutFd_[1], 1);
        dup2(stdErrFd_[1], 2); // 2:The value of parameter
        if (execl("/bin/sh", "sh", "-c", command.c_str(), nullptr) == -1) {
            HILOG_ERROR("ChildProcess:: execl command failed");
            _exit(127); // 127:The parameter value
        }
    }

    void ChildProcess::Spawn(napi_env env, napi_value command)
    {
        if (CreatePipes() != 0) {
            return;
        }
        std::string strCommnd = RequireStrValue(env, command);
        pid_t pid = fork();
        if (!pid) {
            ExecChild(strCommnd);
        } else if (pid > 0) {
            if (optionsInfo_ == nullptr) {
                HILOG_ERROR("ChildProcess:: optionsInfo_ is nullptr");
                CloseFd(stdOutFd_[0]);
                CloseFd(stdOutFd_[1]);
                CloseFd(stdErrFd_[0]);
                CloseFd(stdErrFd_[1]);
                return;
            }
            optionsInfo_->pid = pid;
            pid_ = pid;
            ppid_ = getpid();
            CreateWorker(env);
            StartTimeoutWork(env);
            CloseFd(stdErrFd_[1]);
            CloseFd(stdOutFd_[1]);
        } else {
            HILOG_ERROR("ChildProcess:: child process create failed");
            CloseFd(stdOutFd_[0]);
            CloseFd(stdOutFd_[1]);
            CloseFd(stdErrFd_[0]);
            CloseFd(stdErrFd_[1]);
        }
    }

    void ChildProcess::StartTimeoutWork(napi_env env)
    {
        napi_value resourceName = nullptr;
        napi_create_string_utf8(env, "TimeoutListener", strlen("TimeoutListener"), &resourceName);
        auto holder = std::make_unique<std::shared_ptr<OptionsInfo>>(optionsInfo_);
        napi_status createStatus = napi_create_async_work(
            env, nullptr, resourceName, TimeoutListener,
            [](napi_env env, napi_status status, void* data) {
                auto infoHolder = reinterpret_cast<std::shared_ptr<OptionsInfo>*>(data);
                napi_delete_async_work(env, (*infoHolder)->worker);
                delete infoHolder;
            },
            reinterpret_cast<void*>(holder.get()), &optionsInfo_->worker);
        napi_status queueStatus = napi_generic_failure;
        if (createStatus == napi_ok) {
            queueStatus = napi_queue_async_work_with_qos(env, optionsInfo_->worker,
                napi_qos_user_initiated);
        }
        if (createStatus != napi_ok || queueStatus != napi_ok) {
            HILOG_ERROR("ChildProcess:: timeout work create/queue failed");
            if (optionsInfo_->worker != nullptr) {
                napi_delete_async_work(env, optionsInfo_->worker);
                optionsInfo_->worker = nullptr;
            }
            return;
        }
        // Ownership is transferred to the async work; the complete callback deletes it.
        holder.release();
    }

    napi_value ChildProcess::Wait(napi_env env)
    {
        if (isWait_) {
            int32_t status;
            isWait_ = false;
            if (pid_ <= 0) {
                napi_value res = nullptr;
                napi_get_undefined(env, &res);
                HILOG_ERROR("ChildProcess:: wait without a valid child pid");
                return res;
            }
            waitpid(pid_, &status, 0);
            exitCode_ = status;
        }
        isNeedRun_->store(false, std::memory_order_release);
        napi_value result = nullptr;
        napi_value promise = nullptr;
        napi_deferred deferred = nullptr;
        napi_create_promise(env, &deferred, &promise);
        napi_create_int32(env, static_cast<int8_t>(exitCode_), &result);
        napi_resolve_deferred(env, deferred, result);

        return promise;
    }

    napi_value ChildProcess::GetOutput(napi_env env) const
    {
        if (stdOutInfo_ == nullptr) {
            napi_value res = nullptr;
            NAPI_CALL(env, napi_get_undefined(env, &res));
            HILOG_ERROR("ChildProcess:: stdOutInfo_ is nullptr");
            return res;
        }
        return ResolveStdOutput(env, stdOutInfo_);
    }

    napi_value ChildProcess::GetErrorOutput(napi_env env) const
    {
        if (stdErrInfo_ == nullptr) {
            napi_value res = nullptr;
            NAPI_CALL(env, napi_get_undefined(env, &res));
            HILOG_ERROR("ChildProcess:: stdErrInfo_ is nullptr");
            return res;
        }
        return ResolveStdOutput(env, stdErrInfo_);
    }

    napi_value ChildProcess::ResolveStdOutput(napi_env env, const std::shared_ptr<StdInfo>& info) const
    {
        NAPI_CALL(env, napi_create_promise(env, &info->deferred, &info->promise));
        void* data = nullptr;
        napi_value arrayBuffer = nullptr;
        std::string snapshot;
        {
            std::lock_guard<std::mutex> lock(info->dataMutex);
            snapshot = info->stdData;
        }
        size_t bufferSize = snapshot.size() + 1;
        NAPI_CALL(env, napi_create_arraybuffer(env, bufferSize, &data, &arrayBuffer));
        if (memcpy_s(data, bufferSize, reinterpret_cast<const void*>(snapshot.c_str()),
            snapshot.size()) != EOK) {
            HILOG_ERROR("ChildProcess:: getOutput memcpy_s failed");
            napi_value res = nullptr;
            NAPI_CALL(env, napi_get_undefined(env, &res));
            return res;
        }
        // bufferSize is snapshot.size() + 1: keep the trailing NUL terminator that
        // callers expect from the previous implementation.
        reinterpret_cast<uint8_t*>(data)[snapshot.size()] = 0;

        napi_value result = nullptr;
        NAPI_CALL(env, napi_create_typedarray(env, napi_uint8_array, bufferSize, arrayBuffer, 0, &result));
        NAPI_CALL(env, napi_resolve_deferred(env, info->deferred, result));
        return info->promise;
    }

    napi_value ChildProcess::GetKilled(napi_env env) const
    {
        napi_value result = nullptr;
        NAPI_CALL(env, napi_get_boolean(env, killed_, &result));

        return result;
    }

    napi_value ChildProcess::Getpid(napi_env env) const
    {
        napi_value result = nullptr;
        if (pid_ <= 0) {
            napi_value res = nullptr;
            NAPI_CALL(env, napi_get_undefined(env, &res));
            HILOG_ERROR("ChildProcess:: Getpid without a valid child pid");
            return res;
        }
        NAPI_CALL(env, napi_create_int32(env, pid_, &result));

        return result;
    }

    napi_value ChildProcess::Getppid(napi_env env) const
    {
        napi_value result = nullptr;
        NAPI_CALL(env, napi_create_int32(env, ppid_, &result));

        return result;
    }

    napi_value ChildProcess::GetExitCode(napi_env env) const
    {
        napi_value result = nullptr;
        NAPI_CALL(env, napi_create_int32(env, static_cast<int8_t>(exitCode_), &result));

        return result;
    }

    void ChildProcess::CreateWorker(napi_env env)
    {
        if (optionsInfo_ == nullptr) {
            HILOG_ERROR("ChildProcess:: optionsInfo_ is nullptr");
            return;
        }
        stdOutInfo_ = MakeStdInfo(stdOutFd_[0]);
        stdOutFd_[0] = -1;
        if (stdOutInfo_ != nullptr && !QueueStdioWork(env, stdOutInfo_, "ReadStdOut", ReadStdData, EndStdioWork)) {
            HILOG_ERROR("ChildProcess:: stdout stdio work not queued");
        }
        stdErrInfo_ = MakeStdInfo(stdErrFd_[0]);
        stdErrFd_[0] = -1;
        if (stdErrInfo_ != nullptr && !QueueStdioWork(env, stdErrInfo_, "ReadStdErr", ReadStdData, EndStdioWork)) {
            HILOG_ERROR("ChildProcess:: stderr stdio work not queued");
        }
    }

    std::shared_ptr<StdInfo> ChildProcess::MakeStdInfo(int fd)
    {
        auto info = std::make_shared<StdInfo>();
        info->isNeedRun = isNeedRun_;
        info->fd = fd;
        info->pid = optionsInfo_->pid;
        info->maxBuffSize = optionsInfo_->maxBuffer;
        return info;
    }

    bool ChildProcess::QueueStdioWork(napi_env env, const std::shared_ptr<StdInfo>& info, const char* name,
        napi_async_execute_callback execute, napi_async_complete_callback complete)
    {
        napi_value resourceName = nullptr;
        napi_create_string_utf8(env, name, NAPI_AUTO_LENGTH, &resourceName);
        auto holder = std::make_unique<std::shared_ptr<StdInfo>>(info);
        napi_status createStatus = napi_create_async_work(env, nullptr, resourceName, execute, complete,
            reinterpret_cast<void*>(holder.get()), &info->worker);
        napi_status queueStatus = napi_generic_failure;
        if (createStatus == napi_ok) {
            queueStatus = napi_queue_async_work_with_qos(env, info->worker, napi_qos_user_initiated);
        }
        if (createStatus != napi_ok || queueStatus != napi_ok) {
            HILOG_ERROR("ChildProcess:: stdio work create/queue failed");
            if (info->worker != nullptr) {
                napi_delete_async_work(env, info->worker);
                info->worker = nullptr;
            }
            return false;
        }
        // Ownership is transferred to the async work; EndStdioWork deletes it.
        holder.release();
        return true;
    }

    bool ChildProcess::WaitStdioReadable(const StdInfo& stdInfo)
    {
        struct pollfd pfd = { stdInfo.fd, POLLIN, 0 };
        while (stdInfo.isNeedRun->load(std::memory_order_acquire)) {
            int pollRet = poll(&pfd, 1, POLL_TIMEOUT_MS);
            if (pollRet > 0) {
                return true;
            }
            if (pollRet < 0 && errno != EINTR) {
                HILOG_ERROR("ChildProcess:: stdio poll failed %{public}d", errno);
                return false;
            }
        }
        return poll(&pfd, 1, 0) > 0;
    }

    bool ChildProcess::ReadStdioChunk(StdInfo& stdInfo, char* buffer, bool& discarding)
    {
        auto readSize = read(stdInfo.fd, buffer, MAXSIZE - 1);
        if (readSize == 0) {
            return false;
        }
        if (readSize < 0) {
            if (errno == EINTR) {
                return true;
            }
            HILOG_ERROR("ChildProcess:: stdio read failed %{public}d", errno);
            return false;
        }
        bool overflow = false;
        bool childAlreadyStopped = false;
        {
            std::lock_guard<std::mutex> lock(stdInfo.dataMutex);
            childAlreadyStopped = !stdInfo.isNeedRun->load(std::memory_order_acquire);
            if (!discarding) {
                stdInfo.stdData.append(buffer, static_cast<size_t>(readSize));
                overflow = stdInfo.stdData.size() > static_cast<size_t>(stdInfo.maxBuffSize);
            }
            if (overflow && childAlreadyStopped) {
                discarding = true;
                stdInfo.stdData = stdInfo.stdData.substr(0, stdInfo.maxBuffSize);
                overflow = false;
            }
        }
        if (overflow) {
            if (!uv_kill(static_cast<int>(stdInfo.pid), SIGKILL)) {
                discarding = true;
                stdInfo.isNeedRun->store(false, std::memory_order_release);
                std::lock_guard<std::mutex> lock(stdInfo.dataMutex);
                stdInfo.stdData = stdInfo.stdData.substr(0, stdInfo.maxBuffSize);
            } else {
                HILOG_ERROR("ChildProcess:: stdio maxBuff kill signal failed");
            }
        }
        if (memset_s(buffer, MAXSIZE, '\0', MAXSIZE) != EOK) {
            HILOG_ERROR("ChildProcess:: getOutput memset_s failed");
            return false;
        }
        return true;
    }

    void ChildProcess::ReadStdData(napi_env env, void* data)
    {
        if (data == nullptr) {
            return;
        }
        auto& ctx = *reinterpret_cast<std::shared_ptr<StdInfo>*>(data);
        if (ctx == nullptr || ctx->isNeedRun == nullptr) {
            return;
        }
        auto stdInfo = ctx.get();
        {
            std::lock_guard<std::mutex> lock(stdInfo->dataMutex);
            if (stdInfo->fd < 0) {
                // The destructor already reclaimed an unclaimed read end.
                return;
            }
            stdInfo->fdClaimed = true;
        }
        char childStdio[MAXSIZE] = {0};
        bool discarding = false;
        bool keepReading = true;
        while (keepReading) {
            keepReading = WaitStdioReadable(*stdInfo) &&
                ReadStdioChunk(*stdInfo, childStdio, discarding);
        }
        {
            std::lock_guard<std::mutex> lock(stdInfo->dataMutex);
            CloseFd(stdInfo->fd);
        }
    }

    void ChildProcess::EndStdioWork(napi_env env, napi_status status, void* buffer)
    {
        auto holder = reinterpret_cast<std::shared_ptr<StdInfo>*>(buffer);
        // Only the work's reference is dropped here: the output data stays alive
        // through stdOutInfo_/stdErrInfo_ until the ChildProcess destructor.
        if (*holder != nullptr && (*holder)->worker != nullptr) {
            napi_delete_async_work(env, (*holder)->worker);
            (*holder)->worker = nullptr;
        }
        delete holder;
    }

    int ChildProcess::GetValidSignal(napi_env env, const napi_value signo)
    {
        int32_t sig = 0;
        napi_valuetype valuetype = napi_undefined;
        napi_typeof(env, signo, &valuetype);
        if (valuetype == napi_valuetype::napi_number) {
            napi_get_value_int32(env, signo, &sig);
            return sig;
        } else if (valuetype == napi_valuetype::napi_string) {
            std::string buffer = RequireStrValue(env, signo);
            auto iter = g_signalsMap.find(buffer);
            if (iter != g_signalsMap.end()) {
                sig = iter->second;
                return sig;
            } else {
                return g_signalsMap["SIGTERM"];
            }
        } else {
            return g_signalsMap["SIGTERM"];
        }
    }

    void ChildProcess::Kill(napi_env env, const napi_value signo)
    {
        if (pid_ <= 0) {
            HILOG_ERROR("ChildProcess:: kill without a valid child pid");
            return;
        }
        int signal = GetValidSignal(env, signo);
        std::vector<int32_t> signalType = {SIGINT, SIGQUIT, SIGKILL, SIGTERM};
        if (!kill(pid_, signal)) {
            auto res = std::find(signalType.begin(), signalType.end(), static_cast<int32_t>(signal));
            if (res != signalType.end()) {
                isNeedRun_->store(false, std::memory_order_release);
            }
            killed_ = true;
        } else {
            HILOG_ERROR("ChildProcess:: kill signal failed");
        }
    }

    void ChildProcess::Close()
    {
        int32_t status = 0;
        if (pid_ <= 0) {
            HILOG_ERROR("ChildProcess:: close without a valid child pid");
            return;
        }
        if (isWait_ && !(waitpid(pid_, &status, WNOHANG)) && isNeedRun_->load(std::memory_order_acquire)) {
            if (!kill(pid_, SIGKILL)) {
                waitpid(pid_, &status, 0);
                isWait_ = false;
                exitCode_ = status;
                isNeedRun_->store(false, std::memory_order_release);
            } else {
                HILOG_ERROR("ChildProcess:: close kill SIGKILL signal failed");
            }
        }
    }

    void ChildProcess::TimeoutListener(napi_env env, void* data)
    {
        std::vector<int32_t> signalType = {SIGINT, SIGQUIT, SIGKILL, SIGTERM};
        if (data == nullptr) {
            return;
        }
        auto& ctx = *reinterpret_cast<std::shared_ptr<OptionsInfo>*>(data);
        if (ctx == nullptr || ctx->isNeedRun == nullptr) {
            return;
        }
        auto temp = ctx.get();
        int32_t timeout = temp->timeout * TIME_EXCHANGE;
        if (timeout <= 0) {
            return;
        }
        usleep(static_cast<size_t>(timeout));
        if (temp->isNeedRun->load(std::memory_order_acquire)) {
            if (!kill(temp->pid, temp->killSignal)) {
                auto res = std::find(signalType.begin(), signalType.end(), temp->killSignal);
                if (res != signalType.end()) {
                    temp->isNeedRun->store(false, std::memory_order_release);
                }
            } else {
                HILOG_ERROR("ChildProcess:: timeout kill signal failed");
            }
        }
    }

    void ChildProcess::InitOptionsInfo(napi_env env, napi_value options)
    {
        std::vector<std::string> keyStr = {"timeout", "killSignal", "maxBuffer"};
        optionsInfo_ = std::make_shared<OptionsInfo>();
        size_t size = keyStr.size();
        for (size_t i = 0; i < size; i++) {
            napi_status status = napi_ok;
            napi_value property = nullptr;
            napi_get_named_property(env, options, keyStr[i].c_str(), &property);
            switch (i) {
                case 0:
                    status = napi_get_value_int32(env, property, &optionsInfo_->timeout);
                    if (status != napi_ok) {
                        optionsInfo_->timeout = 0;
                    }
                    break;
                case 1:
                    optionsInfo_->killSignal = GetValidSignal(env, property);
                    break;
                case 2: // 2:The parameter value
                    status = napi_get_value_int64(env, property, &optionsInfo_->maxBuffer);
                    if (status != napi_ok) {
                        optionsInfo_->maxBuffer = static_cast<int64_t>(MAXSIZE) * static_cast<int64_t>(MAXSIZE);
                    }
                    break;
                default:
                    break;
            }
        }
        optionsInfo_->isNeedRun = isNeedRun_;
    }

    std::string ChildProcess::RequireStrValue(napi_env env, const napi_value strValue)
    {
        size_t bufferSize = 0;
        if (napi_get_value_string_utf8(env, strValue, nullptr, 0, &bufferSize) != napi_ok) {
            HILOG_ERROR("ChildProcess:: can not get strValue size");
            return "";
        }
        std::string result = "";
        result.reserve(bufferSize + 1);
        result.resize(bufferSize);
        if (napi_get_value_string_utf8(env, strValue, result.data(), bufferSize + 1, &bufferSize) != napi_ok) {
            HILOG_ERROR("ChildProcess:: can not get strValue value");
            return "";
        }
        return result;
    }

    ChildProcess::~ChildProcess()
    {
        CloseFd(stdOutFd_[0]);
        CloseFd(stdErrFd_[0]);
        CloseFd(stdOutFd_[1]);
        CloseFd(stdErrFd_[1]);
        if (stdOutInfo_ != nullptr) {
            std::lock_guard<std::mutex> lock(stdOutInfo_->dataMutex);
            if (!stdOutInfo_->fdClaimed) {
                CloseFd(stdOutInfo_->fd);
            }
        }
        if (stdErrInfo_ != nullptr) {
            std::lock_guard<std::mutex> lock(stdErrInfo_->dataMutex);
            if (!stdErrInfo_->fdClaimed) {
                CloseFd(stdErrInfo_->fd);
            }
        }
        if (isWait_ && pid_ > 0) {
            int32_t status = 0;
            waitpid(pid_, &status, 0);
            isWait_ = false;
        }
        isNeedRun_->store(false, std::memory_order_release);
    }
} // namespace OHOS::JsSysModule::Process
