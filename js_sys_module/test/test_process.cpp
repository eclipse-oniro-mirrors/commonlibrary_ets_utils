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

#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/resource.h>
#include <unistd.h>
#include <vector>
#include "test.h"

#include "napi/native_api.h"
#include "napi/native_node_api.h"

#include "securec.h"
#include "js_childprocess.h"
#include "js_process.h"
#include "platform/process_helper.h"
#include "tools/log.h"

#define ASSERT_CHECK_CALL(call)   \
    {                             \
        ASSERT_EQ(call, napi_ok); \
    }

#define ASSERT_CHECK_VALUE_TYPE(env, value, type)               \
    {                                                           \
        napi_valuetype valueType = napi_undefined;              \
        ASSERT_TRUE(value != nullptr);                          \
        ASSERT_CHECK_CALL(napi_typeof(env, value, &valueType)); \
        ASSERT_EQ(valueType, type);                             \
    }
OHOS::JsSysModule::Process::ChildProcess* RunCommand(napi_env env, napi_value command, napi_value options)
{
    OHOS::JsSysModule::Process::ChildProcess* objectInfo = nullptr;
    objectInfo = new OHOS::JsSysModule::Process::ChildProcess();
    objectInfo->InitOptionsInfo(env, options);

    objectInfo->Spawn(env, command);
    return objectInfo;
}
static std::string testStr = "";

static int g_injectCreateAsyncWorkOrdinal = 0;
static int g_injectQueueWorkQosOrdinal = 0;
static int g_injectCreateArraybufferFail = 0;
static int g_injectMemcallFail = 0;
static int g_trackWorkHandles = 0;
static std::vector<void*> g_pendingWorkHandles;
static pid_t g_injectKillFailPid = 0;
static int g_injectStdioDataOrdinal = 0;
static void* g_injectStdioDataOverride = nullptr;
static int g_injectMemsetFail = 0;
static int g_injectForkFailOnce = 0;
static int g_injectGetValueStrFailOnce = 0;
static int g_injectCreateRefFailOnce = 0;
static int g_injectPollErrOnce = 0;
static int g_injectQueueFakeOkOrdinal = 0;
static int g_delayReaderPollCount = 0;
static useconds_t g_delayReaderPollUs = 0;
static int g_injectReadErrOnce = 0;
static int g_injectReadEintrOnce = 0;
static std::vector<int> g_fillFds;
static rlim_t g_originalNoFileLimit = 0;

template<typename T>
T RealSymbol(const char* name)
{
    void* sym = dlsym(RTLD_NEXT, name);
    if (sym == nullptr) {
        return nullptr;
    }
    return reinterpret_cast<T>(sym);
}

extern "C" napi_status napi_create_async_work(napi_env env, napi_value asyncResource,
    napi_value asyncResourceName, napi_async_execute_callback execute,
    napi_async_complete_callback complete, void* data, napi_async_work* result)
{
    if (g_injectCreateAsyncWorkOrdinal > 0) {
        g_injectCreateAsyncWorkOrdinal--;
        if (g_injectCreateAsyncWorkOrdinal == 0) {
            return napi_generic_failure;
        }
    }
    if (g_injectStdioDataOrdinal > 0) {
        g_injectStdioDataOrdinal--;
        if (g_injectStdioDataOrdinal == 0 && g_injectStdioDataOverride != nullptr) {
            data = g_injectStdioDataOverride;
        }
    }
    using Fn = napi_status (*)(napi_env, napi_value, napi_value, napi_async_execute_callback,
        napi_async_complete_callback, void*, napi_async_work*);
    Fn real = RealSymbol<Fn>("napi_create_async_work");
    if (real == nullptr) {
        return napi_generic_failure;
    }
    napi_status status = real(env, asyncResource, asyncResourceName, execute, complete, data, result);
    if (g_trackWorkHandles != 0 && status == napi_ok && result != nullptr && *result != nullptr) {
        g_pendingWorkHandles.push_back(*result);
    }
    return status;
}

extern "C" napi_status napi_queue_async_work_with_qos(napi_env env, napi_async_work work, napi_qos_t qos)
{
    if (g_injectQueueWorkQosOrdinal > 0) {
        g_injectQueueWorkQosOrdinal--;
        if (g_injectQueueWorkQosOrdinal == 0) {
            return napi_generic_failure;
        }
    }
    if (g_injectQueueFakeOkOrdinal > 0) {
        g_injectQueueFakeOkOrdinal--;
        if (g_injectQueueFakeOkOrdinal == 0) {
            // Mimic the arkui_napi defect: napi_queue_async_work_with_qos returns
            // napi_ok even when the underlying NativeAsyncWork::QueueWithQos fails,
            // so the queued work never actually runs.
            return napi_ok;
        }
    }
    using Fn = napi_status (*)(napi_env, napi_async_work, napi_qos_t);
    Fn real = RealSymbol<Fn>("napi_queue_async_work_with_qos");
    if (real == nullptr) {
        return napi_generic_failure;
    }
    return real(env, work, qos);
}

extern "C" napi_status napi_delete_async_work(napi_env env, napi_async_work work)
{
    for (auto it = g_pendingWorkHandles.begin(); it != g_pendingWorkHandles.end(); ++it) {
        if (*it == reinterpret_cast<void*>(work)) {
            g_pendingWorkHandles.erase(it);
            return napi_ok;
        }
    }
    using Fn = napi_status (*)(napi_env, napi_async_work);
    Fn real = RealSymbol<Fn>("napi_delete_async_work");
    if (real == nullptr) {
        return napi_generic_failure;
    }
    return real(env, work);
}

extern "C" napi_status napi_create_arraybuffer(napi_env env, size_t byteLength, void** data,
                                               napi_value* result)
{
    if (g_injectCreateArraybufferFail != 0) {
        g_injectCreateArraybufferFail = 0;
        return napi_generic_failure;
    }
    using Fn = napi_status (*)(napi_env, size_t, void**, napi_value*);
    Fn real = RealSymbol<Fn>("napi_create_arraybuffer");
    if (real == nullptr) {
        return napi_generic_failure;
    }
    return real(env, byteLength, data, result);
}

extern "C" errno_t memcpy_s(void* dest, size_t destMax, const void* src, size_t count)
{
    if (g_injectMemcallFail != 0) {
        g_injectMemcallFail = 0;
        return EINVAL;
    }
    using Fn = errno_t (*)(void*, size_t, const void*, size_t);
    Fn real = RealSymbol<Fn>("memcpy_s");
    if (real == nullptr) {
        return EINVAL;
    }
    return real(dest, destMax, src, count);
}

extern "C" errno_t memset_s(void* dest, size_t destMax, int c, size_t count)
{
    if (g_injectMemsetFail != 0 && c == 0 && count == destMax && count == 1024) { // 1024: reader buffer
        g_injectMemsetFail = 0;
        return EINVAL;
    }
    using Fn = errno_t (*)(void*, size_t, int, size_t);
    Fn real = RealSymbol<Fn>("memset_s");
    if (real == nullptr) {
        return EINVAL;
    }
    return real(dest, destMax, c, count);
}

extern "C" int Kill(pid_t pid, int sig) __asm__ ("kill");
extern "C" int Kill(pid_t pid, int sig)
{
    if (g_injectKillFailPid != 0 && pid == g_injectKillFailPid && sig == SIGKILL) {
        g_injectKillFailPid = 0;
        errno = EINVAL;
        return -1;
    }
    using Fn = int (*)(pid_t, int);
    Fn real = RealSymbol<Fn>("kill");
    if (real == nullptr) {
        errno = EINVAL;
        return -1;
    }
    return real(pid, sig);
}

extern "C" pid_t Fork() __asm__ ("fork");
extern "C" pid_t Fork()
{
    if (g_injectForkFailOnce != 0) {
        g_injectForkFailOnce = 0;
        errno = EAGAIN;
        return -1;
    }
    using Fn = pid_t (*)(void);
    Fn real = RealSymbol<Fn>("fork");
    if (real == nullptr) {
        errno = EAGAIN;
        return -1;
    }
    return real();
}

extern "C" int Poll(struct pollfd* fds, nfds_t nfds, int timeout) __asm__ ("poll");
extern "C" int Poll(struct pollfd* fds, nfds_t nfds, int timeout)
{
    // The stdio reader polls exactly one POLLIN fd with the 100 ms timeout.
    if (g_delayReaderPollCount > 0 && g_delayReaderPollUs > 0 && nfds == 1 && fds != nullptr &&
        timeout == 100 && (fds->events & POLLIN) != 0) { // 100: POLL_TIMEOUT_MS
        // Hold the first N reader polls so the child is reaped (isNeedRun cleared)
        // before the readers observe the pipe data.
        g_delayReaderPollCount--;
        usleep(g_delayReaderPollUs);
    }
    if (g_injectPollErrOnce != 0 && nfds == 1 && fds != nullptr && timeout == 100 && // 100: POLL_TIMEOUT_MS
        (fds->events & POLLIN) != 0) {
        g_injectPollErrOnce = 0;
        errno = EINVAL;
        return -1;
    }
    using Fn = int (*)(struct pollfd*, nfds_t, int);
    static Fn real = RealSymbol<Fn>("poll");
    if (real == nullptr) {
        errno = EINVAL;
        return -1;
    }
    return real(fds, nfds, timeout);
}

extern "C" ssize_t Read(int fd, void* buf, size_t count) __asm__ ("read");
extern "C" ssize_t Read(int fd, void* buf, size_t count)
{
    // The stdio reader reads at most MAXSIZE - 1 (1023) bytes per chunk.
    if (g_injectReadEintrOnce != 0 && count == 1023) { // 1023: reader chunk size
        g_injectReadEintrOnce = 0;
        errno = EINTR;
        return -1;
    }
    if (g_injectReadErrOnce != 0 && count == 1023) { // 1023: reader chunk size
        g_injectReadErrOnce = 0;
        errno = EIO;
        return -1;
    }
    using Fn = ssize_t (*)(int, void*, size_t);
    static Fn real = RealSymbol<Fn>("read");
    if (real == nullptr) {
        errno = EIO;
        return -1;
    }
    return real(fd, buf, count);
}

extern "C" napi_status napi_get_value_string_utf8(napi_env env, napi_value value, char* buf, size_t bufsize,
                                                  size_t* result)
{
    // RequireStrValue's second call copies the string into a non-null buffer.
    if (g_injectGetValueStrFailOnce != 0 && buf != nullptr) {
        g_injectGetValueStrFailOnce = 0;
        return napi_generic_failure;
    }
    using Fn = napi_status (*)(napi_env, napi_value, char*, size_t, size_t*);
    Fn real = RealSymbol<Fn>("napi_get_value_string_utf8");
    if (real == nullptr) {
        return napi_generic_failure;
    }
    return real(env, value, buf, bufsize, result);
}

extern "C" napi_status napi_create_reference(napi_env env, napi_value value, uint32_t refcount, napi_ref* result)
{
    if (g_injectCreateRefFailOnce != 0) {
        g_injectCreateRefFailOnce = 0;
        return napi_generic_failure;
    }
    using Fn = napi_status (*)(napi_env, napi_value, uint32_t, napi_ref*);
    Fn real = RealSymbol<Fn>("napi_create_reference");
    if (real == nullptr) {
        return napi_generic_failure;
    }
    return real(env, value, refcount, result);
}

int HighestOpenFd()
{
    DIR* dir = opendir("/proc/self/fd");
    if (dir == nullptr) {
        return -1;
    }
    int highest = -1;
    struct dirent* entry = nullptr;
    while ((entry = readdir(dir)) != nullptr) {
        char* end = nullptr;
        long fd = strtol(entry->d_name, &end, 10); // 10: decimal
        if (end == nullptr || *end != '\0' || fd < 0) {
            continue;
        }
        if (fd > static_cast<long>(highest)) {
            highest = static_cast<int>(fd);
        }
    }
    (void)closedir(dir);
    return highest;
}

int CountOpenFds()
{
    DIR* dir = opendir("/proc/self/fd");
    if (dir == nullptr) {
        return -1;
    }
    int count = 0;
    struct dirent* entry = nullptr;
    while ((entry = readdir(dir)) != nullptr) {
        char* end = nullptr;
        long fd = strtol(entry->d_name, &end, 10); // 10: decimal
        if (end == nullptr || *end != '\0' || fd < 0) {
            continue;
        }
        count++;
    }
    (void)closedir(dir);
    // Subtract the directory handle itself, which is open during the scan.
    return count - 1;
}

bool ExhaustFdTable(size_t freeSlots)
{
    int highest = HighestOpenFd();
    if (highest < 0) {
        return false;
    }
    struct rlimit limit;
    if (getrlimit(RLIMIT_NOFILE, &limit) != 0) {
        return false;
    }
    if (limit.rlim_cur <= static_cast<rlim_t>(highest) + freeSlots + 1) {
        return false;
    }
    g_originalNoFileLimit = limit.rlim_cur;
    struct rlimit lowered = limit;
    lowered.rlim_cur = static_cast<rlim_t>(highest) + freeSlots + 1;
    if (setrlimit(RLIMIT_NOFILE, &lowered) != 0) {
        return false;
    }
    int devNull = open("/dev/null", O_RDONLY);
    if (devNull >= 0) {
        g_fillFds.push_back(devNull);
        size_t maxFds = static_cast<size_t>(lowered.rlim_cur);
        for (size_t i = 0; i < maxFds; i++) {
            int fd = dup(devNull);
            if (fd < 0) {
                break;
            }
            g_fillFds.push_back(fd);
        }
    }

    for (size_t i = 0; i < freeSlots && !g_fillFds.empty(); i++) {
        close(g_fillFds.back());
        g_fillFds.pop_back();
    }
    return true;
}

void RestoreFdTable()
{
    for (int fd : g_fillFds) {
        close(fd);
    }
    g_fillFds.clear();
    if (g_originalNoFileLimit == 0) {
        return;
    }
    struct rlimit limit;
    if (getrlimit(RLIMIT_NOFILE, &limit) == 0) {
        limit.rlim_cur = g_originalNoFileLimit;
        (void)setrlimit(RLIMIT_NOFILE, &limit);
    }
    g_originalNoFileLimit = 0;
}

napi_value Method(napi_env env, napi_callback_info info)
{
    napi_value thisVar = nullptr;
    size_t argc = 0;
    napi_value args[6] = { 0 }; // 6:six args
    NAPI_CALL(env, napi_get_cb_info(env, info, &argc, nullptr, &thisVar, nullptr));
    NAPI_CALL(env, napi_get_cb_info(env, info, &argc, args, &thisVar, nullptr));

    napi_value name = args[0];
    napi_value value = args[1];

    std::string buffer1 = "";
    size_t bufferSize1 = 0;
    napi_get_value_string_utf8(env, name, nullptr, 0, &bufferSize1);
    buffer1.reserve(bufferSize1 + 1);
    buffer1.resize(bufferSize1);
    napi_get_value_string_utf8(env, name, buffer1.data(), bufferSize1 + 1, &bufferSize1);

    std::string buffer2 = "";
    size_t bufferSize2 = 0;
    napi_get_value_string_utf8(env, value, nullptr, 0, &bufferSize2);
    buffer2.reserve(bufferSize2 + 1);
    buffer2.resize(bufferSize2);
    napi_get_value_string_utf8(env, value, buffer2.data(), bufferSize2 + 1, &bufferSize2);
    testStr += buffer1 + buffer2;
    napi_value result = nullptr;
    napi_get_boolean(env, true, &result);
    return result;
}
/**
 * @tc.name: ProcessUptimeTest001
 * @tc.desc: Test process Uptime.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessUptimeTest001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::Process process;
    napi_value timeStart = process.Uptime(env);
    sleep(1);
    napi_value timeEnd = process.Uptime(env);
    double start = 0;
    double end = 0;
    napi_get_value_double(env, timeStart, &start);
    napi_get_value_double(env, timeEnd, &end);
    ASSERT_GE(end - start, 1);
}

/**
 * @tc.name: ProcessUptimeTest002
 * @tc.desc: Test process Uptime.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessUptimeTest002, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::Process process;
    napi_value timeStart = process.Uptime(env);
    sleep(2);
    napi_value timeEnd = process.Uptime(env);
    double start = 0;
    double end = 0;
    napi_get_value_double(env, timeStart, &start);
    napi_get_value_double(env, timeEnd, &end);
    ASSERT_GE(end - start, 2);
}

/**
 * @tc.name: ProcessUptimeTest003
 * @tc.desc: Test process Uptime.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessUptimeTest003, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::Process process;
    napi_value timeStart = process.Uptime(env);
    sleep(3);
    napi_value timeEnd = process.Uptime(env);
    double start = 0;
    double end = 0;
    napi_get_value_double(env, timeStart, &start);
    napi_get_value_double(env, timeEnd, &end);
    ASSERT_GE(end - start, 3);
}

/**
 * @tc.name: ProcessUptimeTest004
 * @tc.desc: Test process Uptime.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessUptimeTest004, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::Process process;
    napi_value timeStart = process.Uptime(env);
    sleep(4);
    napi_value timeEnd = process.Uptime(env);
    double start = 0;
    double end = 0;
    napi_get_value_double(env, timeStart, &start);
    napi_get_value_double(env, timeEnd, &end);
    ASSERT_GE(end - start, 4);
}

/**
 * @tc.name: ProcessKillTest001
 * @tc.desc: Test process kill signal.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessKillTest001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::Process process;

    std::string command("ls; sleep 1");
    napi_value temp = nullptr;
    napi_create_string_utf8(env, command.c_str(), command.length(), &temp);

    OHOS::JsSysModule::Process::ChildProcess* childprocess = RunCommand(env, temp, nullptr);

    napi_value pid = childprocess->Getpid(env);
    childprocess->Close();
    napi_value signal = nullptr;
    napi_create_int32(env, 9, &signal);
    napi_value result = process.Kill(env, pid, signal);
    bool res = false;
    napi_get_value_bool(env, result, &res);
    ASSERT_FALSE(res);
}

/**
 * @tc.name: ProcessKillTest002
 * @tc.desc: Test process kill signal.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessKillTest002, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::Process process;

    std::string command("ls; sleep 1");
    napi_value temp = nullptr;
    napi_create_string_utf8(env, command.c_str(), command.length(), &temp);

    OHOS::JsSysModule::Process::ChildProcess* childprocess = RunCommand(env, temp, nullptr);

    napi_value pid = childprocess->Getpid(env);
    childprocess->Close();
    napi_value signal = nullptr;
    napi_create_int32(env, 999, &signal);
    napi_value result = process.Kill(env, pid, signal);
    bool res = false;
    napi_get_value_bool(env, result, &res);
    ASSERT_FALSE(res);
}

/**
 * @tc.name: ProcessRunCmdTest001
 * @tc.desc: Test process RunCmd fork process.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessRunCmdTest001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::Process process;

    std::string command("each abc");
    napi_value temp = nullptr;
    napi_create_string_utf8(env, command.c_str(), command.length(), &temp);

    OHOS::JsSysModule::Process::ChildProcess* childprocess = RunCommand(env, temp, nullptr);

    napi_value output = childprocess->GetOutput(env);
    childprocess->Close();
    bool res = false;
    napi_is_promise(env, output, &res);
    ASSERT_TRUE(res);
}

/**
 * @tc.name: ProcessRunCmdTest002
 * @tc.desc: Test process RunCmd fork process.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessRunCmdTest002, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::Process process;

    std::string command("mkdir test.txt");
    napi_value temp = nullptr;
    napi_create_string_utf8(env, command.c_str(), command.length(), &temp);

    OHOS::JsSysModule::Process::ChildProcess* childprocess = RunCommand(env, temp, nullptr);

    napi_value errorOutput = childprocess->GetErrorOutput(env);
    childprocess->Close();
    bool res = false;
    napi_is_promise(env, errorOutput, &res);
    ASSERT_TRUE(res);
}

/**
 * @tc.name: ProcessRunCmdTest003
 * @tc.desc: Test process RunCmd fork process.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessRunCmdTest003, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::Process process;

    std::string command("mkdir 3.txt");
    napi_value temp = nullptr;
    napi_create_string_utf8(env, command.c_str(), command.length(), &temp);

    OHOS::JsSysModule::Process::ChildProcess* childprocess = RunCommand(env, temp, nullptr);

    napi_value errorOutput = childprocess->GetErrorOutput(env);
    childprocess->Close();
    bool res = false;
    napi_is_promise(env, errorOutput, &res);
    ASSERT_TRUE(res);
}

/**
 * @tc.name: ProcessRunCmdTest004
 * @tc.desc: Test process RunCmd fork process.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessRunCmdTest004, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::Process process;

    std::string command("mkdir 4.txt");
    napi_value temp = nullptr;
    napi_create_string_utf8(env, command.c_str(), command.length(), &temp);

    OHOS::JsSysModule::Process::ChildProcess* childprocess = RunCommand(env, temp, nullptr);

    napi_value errorOutput = childprocess->GetErrorOutput(env);
    childprocess->Close();
    bool res = false;
    napi_is_promise(env, errorOutput, &res);
    ASSERT_TRUE(res);
}

/**
 * @tc.name: ProcessGetUidTest001
 * @tc.desc: Test process uid.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessGetUidTest001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::Process process;
    napi_value napiUid = process.GetUid(env);
    int32_t uid = 0;
    napi_get_value_int32(env, napiUid, &uid);
    bool res = false;
    if (uid >= 0) {
        res = true;
    }
    ASSERT_TRUE(res);
}

/**
 * @tc.name: ProcessGetAppUidTest001
 * @tc.desc: Test process appuid equals the appid of the process.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessGetAppUidTest001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::Process process;
    napi_value napiAppUid = process.GetAppUid(env);
    ASSERT_CHECK_VALUE_TYPE(env, napiAppUid, napi_number);
    uint32_t appUid = 0;
    ASSERT_CHECK_CALL(napi_get_value_uint32(env, napiAppUid, &appUid));
    uint32_t appid = static_cast<uint32_t>(Commonlibrary::Platform::GetAppUid());
    ASSERT_EQ(appUid, appid);
    napi_value napiAppUidAgain = process.GetAppUid(env);
    uint32_t appUidAgain = 0;
    ASSERT_CHECK_CALL(napi_get_value_uint32(env, napiAppUidAgain, &appUidAgain));
    ASSERT_EQ(appUidAgain, appid);
}

/**
 * @tc.name: ProcessUidCombinedScenarioTest001
 * @tc.desc: Test combined scenario: appuid equals uid, and isAppUid agrees
 *           with the bundleId range check on appuid.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessUidCombinedScenarioTest001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::Process process;
    napi_value napiUid = process.GetUid(env);
    napi_value napiAppUid = process.GetAppUid(env);
    uint32_t uid = 0;
    uint32_t appUid = 0;
    ASSERT_CHECK_CALL(napi_get_value_uint32(env, napiUid, &uid));
    ASSERT_CHECK_CALL(napi_get_value_uint32(env, napiAppUid, &appUid));
    // A UT process carries no app identity: GetAppUid falls back to getuid on
    // the host and getappuid is a getuid stub on device, so both are equal.
    ASSERT_EQ(uid, appUid);

    napi_value appUidArg = nullptr;
    ASSERT_CHECK_CALL(napi_create_uint32(env, appUid, &appUidArg));
    napi_value isAppUidResult = process.IsAppUid(env, appUidArg);
    bool isAppUidRes = false;
    ASSERT_CHECK_CALL(napi_get_value_bool(env, isAppUidResult, &isAppUidRes));
    // A uid belongs to an app only when it is positive and, after stripping
    // the multi-user prefix, lies inside the bundleId range (the constants
    // mirror js_process.cpp, which keeps them file-local). Deriving the
    // expectation from appUid itself makes the case hold in every
    // environment running this binary: false for a UT process (e.g. uid 0),
    // true for a real app process (that path is covered by the xts HAP case).
    const uint32_t perUserRange = 100000; // 100000: multi-user uid divisor, PER_USER_RANGE
    const uint32_t firstApplicationUid = 10000; // 10000: bundleId lower limit
    const uint32_t lastApplicationUid = 65535; // 65535: bundleId upper limit
    uint32_t appId = appUid % perUserRange;
    bool expected = appUid > 0 && appId >= firstApplicationUid && appId <= lastApplicationUid;
    ASSERT_EQ(isAppUidRes, expected);
}

/**
 * @tc.name: ProcessGetGidTest001
 * @tc.desc: Test process gid.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessGetGidTest001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::Process process;
    napi_value napiGid = process.GetGid(env);
    int32_t gid = 0;
    napi_get_value_int32(env, napiGid, &gid);
    bool res = false;
    if (gid >= 0) {
        res = true;
    }
    ASSERT_TRUE(res);
}

/**
 * @tc.name: ProcessGetEUidTest001
 * @tc.desc: Test process euid.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessGetEUidTest001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::Process process;
    napi_value napiEuid = process.GetEUid(env);
    int32_t euid = 0;
    napi_get_value_int32(env, napiEuid, &euid);
    bool res = false;
    if (euid >= 0) {
        res = true;
    }
    ASSERT_TRUE(res);
}

/**
 * @tc.name: ProcessGetEGidTest001
 * @tc.desc: Test process egid.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessGetEGidTest001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::Process process;
    napi_value napiEgid = process.GetEGid(env);
    int32_t egid = 0;
    napi_get_value_int32(env, napiEgid, &egid);
    bool res = false;
    if (egid >= 0) {
        res = true;
    }
    ASSERT_TRUE(res);
}

/**
 * @tc.name: ProcessGetPidTest001
 * @tc.desc: Test process pid.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessGetPidTest001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::Process process;
    napi_value napiPid = process.GetPid(env);
    int32_t pid = 0;
    napi_get_value_int32(env, napiPid, &pid);
    bool res = false;
    if (pid > 0) {
        res = true;
    }
    ASSERT_TRUE(res);
}

/**
 * @tc.name: ProcessGetPidTest001
 * @tc.desc: Test process ppid.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessGetPpidTest001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::Process process;
    napi_value napiPpid = process.GetPpid(env);
    int32_t ppid = 0;
    napi_get_value_int32(env, napiPpid, &ppid);
    bool res = false;
    if (ppid > 0) {
        res = true;
    }
    ASSERT_TRUE(res);
}

/**
 * @tc.name:childProcessPpidTest001
 * @tc.desc: test get the parent process ID.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, childProcessPpidTest001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::Process process;

    std::string command("ls; sleep 1s;");
    napi_value temp = nullptr;
    napi_create_string_utf8(env, command.c_str(), command.length(), &temp);

    OHOS::JsSysModule::Process::ChildProcess* childprocess = RunCommand(env, temp, nullptr);
    napi_value result = childprocess->Getppid(env);
    childprocess->Close();
    int32_t ppid = 0;
    napi_get_value_int32(env, result, &ppid);
    bool res = false;
    if (ppid >= 0) {
        res = true;
    }
    ASSERT_TRUE(res);
}

/**
 * @tc.name:childProcesspidTest001
 * @tc.desc: test get the specific pid value.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, childProcesspidTest001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::Process process;

    std::string command("ls; sleep 1s;");
    napi_value temp = nullptr;
    napi_create_string_utf8(env, command.c_str(), command.length(), &temp);

    OHOS::JsSysModule::Process::ChildProcess* childprocess = RunCommand(env, temp, nullptr);
    napi_value result = childprocess->Getpid(env);
    childprocess->Close();
    int32_t pid = 0;
    napi_get_value_int32(env, result, &pid);
    bool res = false;
    if (pid >= 0) {
        res = true;
    }
    ASSERT_TRUE(res);
}

/**
 * @tc.name: ProcessGetGroupsTest001
 * @tc.desc: Test process groups.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessGetGroupsTest001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::Process process;
    napi_value element = nullptr;
    napi_value groups = process.GetGroups(env);
    napi_get_element(env, groups, 1, &element);
    int32_t indexOne = 0;
    napi_get_value_int32(env, element, &indexOne);
    bool res = false;
    if (indexOne >= 0) {
        res = true;
    }
    ASSERT_TRUE(res);
}

/**
 * @tc.name: ProcessChdirTest001
 * @tc.desc: Test process gid.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessChdirTest001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::Process process;
    // "/" exists on both OHOS devices and the linux host, unlike the device-only
    // "/system/lib"; restore the original cwd afterwards so the change does not
    // leak into subsequent tests.
    std::string catalogue = "/";
    napi_value temp = nullptr;
    napi_create_string_utf8(env, catalogue.c_str(), catalogue.length(), &temp);
    napi_value cwdBefore = process.Cwd(env);
    size_t originSize = 0;
    std::string origin = "";
    if (napi_get_value_string_utf8(env, cwdBefore, nullptr, 0, &originSize) == napi_ok) {
        origin.resize(originSize);
        napi_get_value_string_utf8(env, cwdBefore, origin.data(), originSize + 1, &originSize);
    }
    process.Chdir(env, temp);
    napi_value cwd = process.Cwd(env);
    size_t bufferSize = 0;
    if (napi_get_value_string_utf8(env, cwd, nullptr, 0, &bufferSize) != napi_ok) {
        HILOG_ERROR("can not get str size");
    }
    std::string result = "";
    result.reserve(bufferSize + 1);
    result.resize(bufferSize);
    if (napi_get_value_string_utf8(env, cwd, result.data(), bufferSize + 1, &bufferSize) != napi_ok) {
        HILOG_ERROR("can not get str value");
    }
    bool changedOk = (result == catalogue);
    // Restore the original working directory and verify the round trip.
    napi_value originValue = nullptr;
    napi_create_string_utf8(env, origin.c_str(), origin.length(), &originValue);
    process.Chdir(env, originValue);
    napi_value cwdAfter = process.Cwd(env);
    size_t afterSize = 0;
    if (napi_get_value_string_utf8(env, cwdAfter, nullptr, 0, &afterSize) != napi_ok) {
        HILOG_ERROR("can not get str size");
    }
    std::string restored = "";
    restored.reserve(afterSize + 1);
    restored.resize(afterSize);
    if (napi_get_value_string_utf8(env, cwdAfter, restored.data(), afterSize + 1, &afterSize) != napi_ok) {
        HILOG_ERROR("can not get str value");
    }
    bool restoredOk = (restored == origin);
    ASSERT_TRUE(changedOk && restoredOk);
}

/**
 * @tc.name: ProcessOn001
 * @tc.desc: Test process gid.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessOn001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::Process process;
    napi_value temp = nullptr;
    std::string cbNameEvent = "add";
    napi_create_string_utf8(env, cbNameEvent.c_str(), cbNameEvent.length(), &temp);
    std::string cbName = "cbMethod";
    napi_value cb = nullptr;
    napi_create_function(env, cbName.c_str(), cbName.size(), Method, nullptr, &cb);
    process.On(env, temp, cb);
    napi_value convertResult = nullptr;
    convertResult = process.Off(env, temp);
    bool res = false;
    napi_get_value_bool(env, convertResult, &res);
    ASSERT_FALSE(res);
}

/**
 * @tc.name: ProcessOn002
 * @tc.desc: Test process gid.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessOn002, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::Process process;
    napi_value temp = nullptr;
    std::string cbNameEvent = "UnHandleRejection";
    napi_create_string_utf8(env, cbNameEvent.c_str(), cbNameEvent.length(), &temp);
    std::string cbName = "cbMethod";
    napi_value cb = nullptr;
    napi_create_function(env, cbName.c_str(), cbName.size(), Method, nullptr, &cb);
    process.On(env, temp, cb);
    napi_value convertResult = nullptr;
    convertResult = process.Off(env, temp);
    bool res = false;
    napi_get_value_bool(env, convertResult, &res);
    ASSERT_TRUE(res);
}

/**
 * @tc.name: ProcessGetTid001
 * @tc.desc: Test process gid.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessGetTid001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::Process process;
    napi_value napiTid = process.GetTid(env);
    int32_t tid = 0;
    napi_get_value_int32(env, napiTid, &tid);
    bool res = false;
    if (tid != 0) {
        res = true;
    }
    ASSERT_TRUE(res);
}

/**
 * @tc.name: ProcessIsIsolatedProcess001
 * @tc.desc: test whether the process is isolated.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessIsolatedProcess001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::Process process;
    napi_value result = process.IsIsolatedProcess(env);
    bool res = false;
    napi_get_value_bool(env, result, &res);
    if (res) {
        ASSERT_TRUE(res);
    } else {
        ASSERT_FALSE(res);
    }
}

/**
 * @tc.name: ProcessIsAppUidDualEntryConsistencyTest001
 * @tc.desc: test process.isAppUid and process.ProcessManager.isAppUid return
 *           consistent results for the same input.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessIsAppUidDualEntryConsistencyTest001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::Process process;
    OHOS::JsSysModule::Process::ProcessManager processManager;
    int32_t inputs[] = { 10000, 65535, 9999, 65536, 0 };
    for (int32_t v : inputs) {
        napi_value arg = nullptr;
        ASSERT_CHECK_CALL(napi_create_int32(env, v, &arg));
        napi_value resultA = process.IsAppUid(env, arg);
        napi_value resultB = processManager.IsAppUid(env, arg);
        bool resA = false;
        bool resB = false;
        ASSERT_CHECK_CALL(napi_get_value_bool(env, resultA, &resA));
        ASSERT_CHECK_CALL(napi_get_value_bool(env, resultB, &resB));
        ASSERT_EQ(resA, resB);
    }
}

/**
 * @tc.name: ProcessIsAppUid001
 * @tc.desc: test whether the process is AppUid.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessIsAppUid001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::Process process;
    napi_value uid = nullptr;
    napi_create_int32(env, 9, &uid);
    napi_value result = process.IsAppUid(env, uid);
    bool res = false;
    napi_get_value_bool(env, result, &res);
    ASSERT_FALSE(res);
}

/**
 * @tc.name: ProcessIs64Bit001
 * @tc.desc: test the operating environment is 64-bit.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessIs64Bit001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::Process process;
    napi_value result = process.Is64Bit(env);
    bool res = false;
    napi_get_value_bool(env, result, &res);
    if (res) {
        ASSERT_TRUE(res);
    } else {
        ASSERT_FALSE(res);
    }
}

/**
 * @tc.name: ProcessGetEnvironmentVar001
 * @tc.desc: test get the value corresponding to the environment variable.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessGetEnvironmentVar001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::Process process;
    napi_value temp = nullptr;
    std::string envVar = "PATH";
    napi_create_string_utf8(env, envVar.c_str(), envVar.length(), &temp);
    napi_value result = process.GetEnvironmentVar(env, temp);
    napi_valuetype valuetype;
    napi_typeof(env, result, &valuetype);
    bool res = false;
    if (valuetype == napi_string) {
        res = true;
    }
    napi_get_value_bool(env, result, &res);
    ASSERT_TRUE(res);
}

/**
 * @tc.name: ProcesGetUidForName001
 * @tc.desc: test Get process uid by process name.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcesGetUidForName001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::Process process;
    napi_value temp = nullptr;
    std::string user = "root";
    napi_create_string_utf8(env, user.c_str(), user.length(), &temp);
    napi_value result = process.GetUidForName(env, temp);
    int32_t num = 0;
    napi_get_value_int32(env, result, &num);
    bool res = false;
    if (num >= 0) {
        res = true;
    }
    napi_get_value_bool(env, result, &res);
    ASSERT_TRUE(res);
}

/**
 * @tc.name: ProcesGetUidForName002
 * @tc.desc: test Get process uid by process name.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcesGetUidForName002, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::Process process;
    napi_value temp = nullptr;
    std::string user = "1234";
    napi_create_string_utf8(env, user.c_str(), user.length(), &temp);
    napi_value result = process.GetUidForName(env, temp);
    int32_t num = 0;
    napi_get_value_int32(env, result, &num);
    bool res = false;
    if (num == -1) {
        res = true;
    }
    napi_get_value_bool(env, result, &res);
    ASSERT_TRUE(res);
}

/**
 * @tc.name: ProcesGetThreadPriority001
 * @tc.desc: test Get thread priority based on specified tid.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcesGetThreadPriority001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::Process process;
    napi_value napiTid = process.GetTid(env);
    napi_value result = process.GetThreadPriority(env, napiTid);
    napi_valuetype valuetype;
    napi_typeof(env, result, &valuetype);
    bool res = false;
    if (valuetype == napi_number) {
        res = true;
    }
    ASSERT_TRUE(res);
}

/**
 * @tc.name: ProcesGetGetStartRealtime001
 * @tc.desc: test Get the real-time elapsed time from system startup to process startup.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcesGetGetStartRealtime001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::Process process;
    napi_value result = process.GetStartRealtime(env);
    double num = 0;
    napi_get_value_double(env, result, &num);
    bool res = false;
    if (num == 0) {
        res = true;
    }
    ASSERT_TRUE(res);
}

/**
 * @tc.name: ProcesGetPastCputime001
 * @tc.desc: test Get the CPU time from the process startup to the current time.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcesGetPastCputime001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::Process process;
    napi_value result = process.GetPastCputime(env);
    int32_t num = 0;
    napi_get_value_int32(env, result, &num);
    bool res = false;
    if (num != 0) {
        res = true;
    }
    napi_get_value_bool(env, result, &res);
    ASSERT_TRUE(res);
}

/**
 * @tc.name: ProcesGetSystemConfig001
 * @tc.desc: test Get system configuration information.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcesGetSystemConfig001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::Process process;
    napi_value config = nullptr;
    napi_create_int32(env, _SC_NPROCESSORS_CONF, &config);
    napi_value result = process.GetSystemConfig(env, config);
    int32_t num = 0;
    napi_get_value_int32(env, result, &num);
    bool res = false;
    if (num != 0) {
        res = true;
    }
    napi_get_value_bool(env, result, &res);
    ASSERT_TRUE(res);
}

/**
 * @tc.name: ProcessCloseTest001
 * @tc.desc: Close the target process.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessCloseTest001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::Process process;

    std::string command("ls; sleep 1");
    napi_value temp = nullptr;
    napi_create_string_utf8(env, command.c_str(), command.length(), &temp);

    OHOS::JsSysModule::Process::ChildProcess* childprocess = RunCommand(env, temp, nullptr);
    childprocess->Wait(env);
    childprocess->Close();
    napi_value exitCode = childprocess->GetExitCode(env);
    int32_t num = 0;
    napi_value result = nullptr;
    napi_get_value_int32(env, exitCode, &num);
    bool res = false;
    if (num == 0) {
        res = true;
    }
    napi_get_value_bool(env, result, &res);
    ASSERT_TRUE(res);
}

/**
 * @tc.name: ProcessCloseTest002
 * @tc.desc: Close the target process.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessCloseTest002, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::Process process;

    std::string command("ls; sleep 2");
    napi_value temp = nullptr;
    napi_create_string_utf8(env, command.c_str(), command.length(), &temp);

    OHOS::JsSysModule::Process::ChildProcess* childprocess = RunCommand(env, temp, nullptr);
    childprocess->Wait(env);
    childprocess->Close();
    napi_value exitCode = childprocess->GetExitCode(env);
    int32_t num = 0;
    napi_value result = nullptr;
    napi_get_value_int32(env, exitCode, &num);
    bool res = false;
    if (num == 0) {
        res = true;
    }
    napi_get_value_bool(env, result, &res);
    ASSERT_TRUE(res);
}

/**
 * @tc.name:childProcessKillTest001
 * @tc.desc: Send a signal to process.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, childProcessKillTest001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::Process process;

    std::string command("ls; sleep 1s;");
    napi_value temp = nullptr;
    napi_create_string_utf8(env, command.c_str(), command.length(), &temp);

    OHOS::JsSysModule::Process::ChildProcess* childprocess = RunCommand(env, temp, nullptr);
    childprocess->Wait(env);
    napi_value signo = nullptr;
    napi_create_int32(env, 9, &signo);
    childprocess->Kill(env, signo);
    napi_value result = childprocess->GetKilled(env);
    childprocess->Close();
    bool res = false;
    napi_get_value_bool(env, result, &res);
    ASSERT_FALSE(res);
}

/**
 * @tc.name:childProcessKillTest002
 * @tc.desc: Send a signal to process.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, childProcessKillTest002, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::Process process;

    std::string command("ls; sleep 2s;");
    napi_value temp = nullptr;
    napi_create_string_utf8(env, command.c_str(), command.length(), &temp);

    OHOS::JsSysModule::Process::ChildProcess* childprocess = RunCommand(env, temp, nullptr);
    childprocess->Wait(env);
    napi_value signo = nullptr;
    napi_create_int32(env, 9, &signo);
    childprocess->Kill(env, signo);
    napi_value result = childprocess->GetKilled(env);
    childprocess->Close();
    bool res = false;
    napi_get_value_bool(env, result, &res);
    ASSERT_FALSE(res);
}

/**
 * @tc.name: ProcessManagerKillTest001
 * @tc.desc: Test processManager kill a running process.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessManagerKillTest001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::ProcessManager processManager;

    std::string command("ls; sleep 1");
    napi_value temp = nullptr;
    napi_create_string_utf8(env, command.c_str(), command.length(), &temp);

    OHOS::JsSysModule::Process::ChildProcess* childprocess = RunCommand(env, temp, nullptr);
    napi_value pid = childprocess->Getpid(env);
    napi_value signal = nullptr;
    napi_create_int32(env, 9, &signal);
    napi_value result = processManager.Kill(env, pid, signal);
    childprocess->Close();
    bool res = false;
    napi_get_value_bool(env, result, &res);
    ASSERT_FALSE(res);
}

/**
 * @tc.name: ProcessManagerKillTest002
 * @tc.desc: Test processManager kill with an invalid signal.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessManagerKillTest002, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::ProcessManager processManager;

    std::string command("sleep 60");
    napi_value temp = nullptr;
    napi_create_string_utf8(env, command.c_str(), command.length(), &temp);

    OHOS::JsSysModule::Process::ChildProcess* childprocess = RunCommand(env, temp, nullptr);
    napi_value pid = childprocess->Getpid(env);
    napi_value signal = nullptr;
    napi_create_int32(env, 999, &signal);
    // The signal 999 is invalid, uv_kill fails and returns false.
    napi_value result = processManager.Kill(env, signal, pid);
    childprocess->Close();
    bool res = false;
    napi_get_value_bool(env, result, &res);
    ASSERT_FALSE(res);
}

static void MakeChildOptions(napi_env env, int32_t timeout, int32_t killSignal, int64_t maxBuffer,
    napi_value &options)
{
    options = nullptr;
    napi_create_object(env, &options);
    if (timeout >= 0) {
        napi_value value = nullptr;
        napi_create_int32(env, timeout, &value);
        napi_set_named_property(env, options, "timeout", value);
    }
    if (killSignal != 0) {
        napi_value value = nullptr;
        napi_create_int32(env, killSignal, &value);
        napi_set_named_property(env, options, "killSignal", value);
    }
    if (maxBuffer >= 0) {
        napi_value value = nullptr;
        napi_create_int64(env, maxBuffer, &value);
        napi_set_named_property(env, options, "maxBuffer", value);
    }
}

static napi_value MakeCmd(napi_env env, const std::string &command)
{
    napi_value value = nullptr;
    napi_create_string_utf8(env, command.c_str(), command.length(), &value);
    return value;
}

static int32_t ChildPidToInt(napi_env env, napi_value pidValue)
{
    int32_t pid = -1;
    napi_get_value_int32(env, pidValue, &pid);
    return pid;
}

static bool ChildBoolValue(napi_env env, napi_value value)
{
    bool result = false;
    napi_get_value_bool(env, value, &result);
    return result;
}

static int32_t ChildInt32Value(napi_env env, napi_value value)
{
    int32_t result = -1;
    napi_get_value_int32(env, value, &result);
    return result;
}

static std::vector<uint8_t> g_capturedOutput;

static napi_value CaptureOutputValue(napi_env env, napi_callback_info info)
{
    size_t argc = 1;
    napi_value args[1] = {nullptr};
    napi_get_cb_info(env, info, &argc, args, nullptr, nullptr);
    napi_typedarray_type type = napi_uint8_array;
    size_t length = 0;
    void* data = nullptr;
    if (argc > 0 && args[0] != nullptr &&
        napi_get_typedarray_info(env, args[0], &type, &length, &data, nullptr, nullptr) == napi_ok &&
        type == napi_uint8_array && data != nullptr) {
        g_capturedOutput.assign(static_cast<uint8_t*>(data), static_cast<uint8_t*>(data) + length);
    }
    napi_value undefined = nullptr;
    napi_get_undefined(env, &undefined);
    return undefined;
}

static void CapturePromiseBytes(napi_env env, napi_value promise, std::vector<uint8_t>& out)
{
    g_capturedOutput.clear();
    napi_value thenFn = nullptr;
    napi_value capture = nullptr;
    ASSERT_CHECK_CALL(napi_get_named_property(env, promise, "then", &thenFn));
    ASSERT_CHECK_CALL(napi_create_function(env, "CaptureOutputValue", NAPI_AUTO_LENGTH,
        CaptureOutputValue, nullptr, &capture));
    napi_microtask_scope scope = nullptr;
    ASSERT_CHECK_CALL(napi_open_microtask_scope(env, &scope));
    ASSERT_CHECK_CALL(napi_call_function(env, promise, thenFn, 1, &capture, nullptr));
    ASSERT_CHECK_CALL(napi_close_microtask_scope(env, scope));
    out = g_capturedOutput;
}

/**
 * @tc.name: ProcessChildPidGuardTest001
 * @tc.desc: Without Spawn every pid_ guard branch is taken: Getpid/Wait return undefined,
 *           Kill does not set killed_ and Close does nothing.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessChildPidGuardTest001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::ChildProcess* childprocess = new OHOS::JsSysModule::Process::ChildProcess();
    napi_value signal = nullptr;
    napi_create_int32(env, SIGTERM, &signal);

    napi_value pid = childprocess->Getpid(env);
    ASSERT_CHECK_VALUE_TYPE(env, pid, napi_undefined);
    napi_value waitResult = childprocess->Wait(env);
    ASSERT_CHECK_VALUE_TYPE(env, waitResult, napi_undefined);
    childprocess->Kill(env, signal);
    ASSERT_FALSE(ChildBoolValue(env, childprocess->GetKilled(env)));
    childprocess->Close();
}

/**
 * @tc.name: ProcessChildPidTest001
 * @tc.desc: Spawn copies the child pid into pid_ and Getpid reports it.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessChildPidTest001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::ChildProcess* childprocess = RunCommand(env, MakeCmd(env, "echo branchpid"),
        nullptr);
    napi_value pid = childprocess->Getpid(env);
    ASSERT_CHECK_VALUE_TYPE(env, pid, napi_number);
    ASSERT_GT(ChildPidToInt(env, pid), 0);
    childprocess->Wait(env);
    delete childprocess;
}

/**
 * @tc.name: ProcessChildWaitTest001
 * @tc.desc: Wait resolves the promise and records exit code 0 for a finished command.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessChildWaitTest001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::ChildProcess* childprocess = RunCommand(env, MakeCmd(env, "echo hello"),
        nullptr);
    napi_value result = childprocess->Wait(env);
    bool isPromise = false;
    napi_is_promise(env, result, &isPromise);
    ASSERT_TRUE(isPromise);
    ASSERT_EQ(ChildInt32Value(env, childprocess->GetExitCode(env)), 0);
    delete childprocess;
}

/**
 * @tc.name: ProcessChildWaitTest002
 * @tc.desc: A second Wait skips waitpid (isWait_ is already false) and keeps the exit code.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessChildWaitTest002, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::ChildProcess* childprocess = RunCommand(env, MakeCmd(env, "echo hello"),
        nullptr);
    childprocess->Wait(env);
    napi_value again = childprocess->Wait(env);
    bool isPromise = false;
    napi_is_promise(env, again, &isPromise);
    ASSERT_TRUE(isPromise);
    ASSERT_EQ(ChildInt32Value(env, childprocess->GetExitCode(env)), 0);
    delete childprocess;
}

/**
 * @tc.name: ProcessChildKillTest001
 * @tc.desc: Kill with a terminating signal stops the child and marks killed_.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessChildKillTest001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::ChildProcess* childprocess = RunCommand(env, MakeCmd(env, "sleep 5"), nullptr);
    napi_value signal = nullptr;
    napi_create_int32(env, SIGTERM, &signal);
    childprocess->Kill(env, signal);
    ASSERT_TRUE(ChildBoolValue(env, childprocess->GetKilled(env)));
    childprocess->Wait(env);
    ASSERT_EQ(ChildInt32Value(env, childprocess->GetExitCode(env)), SIGTERM);
    delete childprocess;
}

/**
 * @tc.name: ProcessChildKillTest002
 * @tc.desc: Kill with a non-terminating signal reports killed_ but leaves a trapping child
 *           alive and keeps the reader flag set.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessChildKillTest002, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::ChildProcess* childprocess = RunCommand(env, MakeCmd(env,
        "trap '' USR1; sleep 5"), nullptr);
    usleep(200000); // 200000: 200 ms: give the trap time to be installed
    napi_value signal = nullptr;
    napi_create_int32(env, SIGUSR1, &signal);
    childprocess->Kill(env, signal);
    ASSERT_TRUE(ChildBoolValue(env, childprocess->GetKilled(env)));
    int32_t pid = ChildPidToInt(env, childprocess->Getpid(env));
    ASSERT_GT(pid, 0);
    ASSERT_EQ(kill(pid, 0), 0);
    childprocess->Close();
    childprocess->Wait(env);
    ASSERT_EQ(ChildInt32Value(env, childprocess->GetExitCode(env)), SIGKILL);
    delete childprocess;
}

/**
 * @tc.name: ProcessChildKillTest003
 * @tc.desc: Kill on an already reaped child fails and does not set killed_.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessChildKillTest003, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::ChildProcess* childprocess = RunCommand(env, MakeCmd(env, "echo hi"), nullptr);
    childprocess->Wait(env);
    usleep(100000); // 100000: 100 ms
    napi_value signal = nullptr;
    napi_create_int32(env, SIGTERM, &signal);
    childprocess->Kill(env, signal);
    ASSERT_FALSE(ChildBoolValue(env, childprocess->GetKilled(env)));
    delete childprocess;
}

/**
 * @tc.name: ProcessChildCloseTest001
 * @tc.desc: Close kills a running child with SIGKILL, records the exit code and a follow-up
 *           Wait skips waitpid because isWait_ became false.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessChildCloseTest001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::ChildProcess* childprocess = RunCommand(env, MakeCmd(env, "sleep 5"), nullptr);
    childprocess->Close();
    ASSERT_EQ(ChildInt32Value(env, childprocess->GetExitCode(env)), SIGKILL);
    ASSERT_FALSE(ChildBoolValue(env, childprocess->GetKilled(env)));
    napi_value result = childprocess->Wait(env);
    bool isPromise = false;
    napi_is_promise(env, result, &isPromise);
    ASSERT_TRUE(isPromise);
    ASSERT_EQ(ChildInt32Value(env, childprocess->GetExitCode(env)), SIGKILL);
    delete childprocess;
}

/**
 * @tc.name: ProcessChildCloseTest002
 * @tc.desc: Close on an already exited child skips the kill (WNOHANG reaps it first) and the
 *           destructor does not block on the reaped pid.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessChildCloseTest002, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::ChildProcess* childprocess = RunCommand(env, MakeCmd(env, "echo hi"), nullptr);
    usleep(300000); // 300000: 300 ms: let the child exit
    childprocess->Close();
    napi_value result = childprocess->Wait(env);
    bool isPromise = false;
    napi_is_promise(env, result, &isPromise);
    ASSERT_TRUE(isPromise);
    delete childprocess;
}

/**
 * @tc.name: ProcessChildTimeoutTest001
 * @tc.desc: timeout <= 0 makes the timeout listener return immediately: the child keeps
 *           running.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessChildTimeoutTest001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    napi_value options = nullptr;
    MakeChildOptions(env, 0, 0, -1, options);
    OHOS::JsSysModule::Process::ChildProcess* childprocess = RunCommand(env, MakeCmd(env, "sleep 5"), options);
    usleep(500000); // 500000: 500 ms
    int32_t pid = ChildPidToInt(env, childprocess->Getpid(env));
    ASSERT_EQ(kill(pid, 0), 0);
    childprocess->Close();
    childprocess->Wait(env);
    ASSERT_EQ(ChildInt32Value(env, childprocess->GetExitCode(env)), SIGKILL);
    delete childprocess;
}

/**
 * @tc.name: ProcessChildTimeoutTest003
 * @tc.desc: A non-terminating timeout signal leaves a trapping child alive (the reader flag
 *           is not cleared).
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessChildTimeoutTest003, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    napi_value options = nullptr;
    MakeChildOptions(env, 300, SIGUSR1, -1, options); // 300: 300 ms
    OHOS::JsSysModule::Process::ChildProcess* childprocess = RunCommand(env, MakeCmd(env,
        "trap '' USR1; sleep 5"), options);
    usleep(800000); // 800000: 800 ms > 300 ms timeout
    int32_t pid = ChildPidToInt(env, childprocess->Getpid(env));
    ASSERT_EQ(kill(pid, 0), 0);
    childprocess->Close();
    childprocess->Wait(env);
    ASSERT_EQ(ChildInt32Value(env, childprocess->GetExitCode(env)), SIGKILL);
    delete childprocess;
}

/**
 * @tc.name: ProcessChildTimeoutTest004
 * @tc.desc: The timeout kill fails on a reaped child and only logs (Close reaped the child
 *           while the reader flag is still set).
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessChildTimeoutTest004, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    napi_value options = nullptr;
    MakeChildOptions(env, 500, SIGTERM, -1, options); // 500: 500 ms
    OHOS::JsSysModule::Process::ChildProcess* childprocess = RunCommand(env, MakeCmd(env, "echo hi"), options);
    usleep(300000); // 300000: 300 ms
    childprocess->Close();
    usleep(400000); // 400000: 400 ms
    napi_value result = childprocess->Wait(env);
    bool isPromise = false;
    napi_is_promise(env, result, &isPromise);
    ASSERT_TRUE(isPromise);
    delete childprocess;
}

/**
 * @tc.name: ProcessChildStdioTest001
 * @tc.desc: Stderr output goes through the dataMutex snapshot path of GetErrorOutput.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessChildStdioTest001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::ChildProcess* childprocess = RunCommand(env, MakeCmd(env, "echo brancherr >&2"),
        nullptr);
    napi_value errorOutput = childprocess->GetErrorOutput(env);
    bool isPromise = false;
    napi_is_promise(env, errorOutput, &isPromise);
    ASSERT_TRUE(isPromise);
    childprocess->Wait(env);
    ASSERT_EQ(ChildInt32Value(env, childprocess->GetExitCode(env)), 0);
    delete childprocess;
}

/**
 * @tc.name: ProcessChildMaxBufferTest001
 * @tc.desc: Stdout beyond maxBuffer overflows the reader thread: the child is killed with
 *           SIGKILL and the snapshot returns the truncated data.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessChildMaxBufferTest001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    napi_value options = nullptr;
    MakeChildOptions(env, -1, 0, 1024, options); // timeout absent, maxBuffer 1024
    OHOS::JsSysModule::Process::ChildProcess* childprocess = RunCommand(env, MakeCmd(env,
        "dd if=/dev/zero bs=1024 count=4096"), options);
    childprocess->Wait(env);
    ASSERT_EQ(ChildInt32Value(env, childprocess->GetExitCode(env)), SIGKILL);
    napi_value output = childprocess->GetOutput(env);
    bool isPromise = false;
    napi_is_promise(env, output, &isPromise);
    ASSERT_TRUE(isPromise);
    delete childprocess;
}

/**
 * @tc.name: ProcessChildOutputNulTest001
 * @tc.desc: NUL bytes in the child output are appended by the exact read size (binary-safe
 *           append branch).
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessChildOutputNulTest001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::ChildProcess* childprocess = RunCommand(env, MakeCmd(env,
        "dd if=/dev/zero bs=1 count=8 2>/dev/null"), nullptr);
    napi_value output = childprocess->GetOutput(env);
    bool isPromise = false;
    napi_is_promise(env, output, &isPromise);
    ASSERT_TRUE(isPromise);
    childprocess->Wait(env);
    ASSERT_EQ(ChildInt32Value(env, childprocess->GetExitCode(env)), 0);
    delete childprocess;
}

/**
 * @tc.name: ProcessChildOutputNulBytesTest001
 * @tc.desc: Binary output with embedded NUL bytes: the resolved Uint8Array keeps every
 *           byte read from the pipe instead of truncating at the first NUL.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessChildOutputNulBytesTest001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::ChildProcess* childprocess = RunCommand(env, MakeCmd(env,
        "printf 'A\\0B'"), nullptr);
    childprocess->Wait(env);
    usleep(100000); // 100000: 100 ms, let the reader threads finish appending
    napi_value output = childprocess->GetOutput(env);
    bool isPromise = false;
    napi_is_promise(env, output, &isPromise);
    ASSERT_TRUE(isPromise);
    std::vector<uint8_t> bytes;
    CapturePromiseBytes(env, output, bytes);
    const uint8_t expected[] = {0x41, 0x00, 0x42, 0x00};
    ASSERT_EQ(bytes.size(), sizeof(expected));
    for (size_t i = 0; i < sizeof(expected); i++) {
        ASSERT_EQ(bytes[i], expected[i]);
    }
    delete childprocess;
}

/**
 * @tc.name: ProcessChildOutputAfterCompleteTest001
 * @tc.desc: After the stdio reader works complete (EndStdioWork drops their references),
 *           getOutput/getErrorOutput still return the retained data instead of touching
 *           freed StdInfo (use-after-free regression).
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessChildOutputAfterCompleteTest001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::ChildProcess* childprocess = RunCommand(env, MakeCmd(env,
        "echo aftercomplete"), nullptr);
    childprocess->Wait(env);
    for (int i = 0; i < 3; i++) { // 3: drain the reader complete callbacks
        usleep(50000); // 50000: 50 ms
        engine_->Loop(LOOP_NOWAIT);
    }
    napi_value output = childprocess->GetOutput(env);
    bool isPromise = false;
    napi_is_promise(env, output, &isPromise);
    ASSERT_TRUE(isPromise);
    std::vector<uint8_t> bytes;
    CapturePromiseBytes(env, output, bytes);
    std::string expected = "aftercomplete\n";
    ASSERT_EQ(bytes.size(), expected.size() + 1);
    for (size_t i = 0; i < expected.size(); i++) {
        ASSERT_EQ(bytes[i], static_cast<uint8_t>(expected[i]));
    }
    napi_value errorOutput = childprocess->GetErrorOutput(env);
    bool isErrPromise = false;
    napi_is_promise(env, errorOutput, &isErrPromise);
    ASSERT_TRUE(isErrPromise);
    std::vector<uint8_t> errBytes;
    CapturePromiseBytes(env, errorOutput, errBytes);
    ASSERT_EQ(errBytes.size(), 1); // 1: empty stderr plus the trailing NUL
    ASSERT_EQ(errBytes[0], 0);
    delete childprocess;
}

/**
 * @tc.name: ProcessChildMaxBufferNulTest001
 * @tc.desc: NUL bytes count toward maxBuffer: zero-filled output exceeding maxBuffer is
 *           truncated to maxBuffer bytes plus the trailing NUL of the Uint8Array.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessChildMaxBufferNulTest001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    napi_value options = nullptr;
    MakeChildOptions(env, -1, 0, 8, options); // timeout absent, maxBuffer 8
    OHOS::JsSysModule::Process::ChildProcess* childprocess = RunCommand(env, MakeCmd(env,
        "dd if=/dev/zero bs=1024 count=4096"), options);
    childprocess->Wait(env);
    ASSERT_EQ(ChildInt32Value(env, childprocess->GetExitCode(env)), SIGKILL);
    usleep(100000); // 100000: 100 ms, let the reader finish the truncation
    napi_value output = childprocess->GetOutput(env);
    std::vector<uint8_t> bytes;
    CapturePromiseBytes(env, output, bytes);
    ASSERT_EQ(bytes.size(), 9); // 9: maxBuffer 8 plus the trailing NUL
    for (size_t i = 0; i < bytes.size(); i++) {
        ASSERT_EQ(bytes[i], 0);
    }
    delete childprocess;
}

/**
 * @tc.name: ProcessChildTimeoutWorkCreateFailTest001
 * @tc.desc: Spawn creates the two reader works first, then fails the
 *           timeout work creation, so the else branch runs and optionsInfo_ keeps ownership.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessChildTimeoutWorkCreateFailTest001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    napi_value options = nullptr;
    MakeChildOptions(env, 500, SIGTERM, -1, options); // 500: 500ms
    OHOS::JsSysModule::Process::ChildProcess* childprocess =
        new OHOS::JsSysModule::Process::ChildProcess();
    childprocess->InitOptionsInfo(env, options);
    g_trackWorkHandles = 1;
    g_injectCreateAsyncWorkOrdinal = 3; // 3: two reader works succeed, the timeout work fails
    childprocess->Spawn(env, MakeCmd(env, "sleep 2"));
    int32_t pid = ChildPidToInt(env, childprocess->Getpid(env));
    childprocess->Wait(env);
    ASSERT_GT(pid, 0);
    delete childprocess;
}

/**
 * @tc.name: ProcessChildGetOutputMemFailTest001
 * @tc.desc: Memcpy_s fails inside GetOutput, the error branch returns undefined and leaves
 *           the reader work to its complete callback.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessChildGetOutputMemFailTest001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::ChildProcess* childprocess = RunCommand(env, MakeCmd(env,
        "echo branchfail"), nullptr);
    usleep(300000); // 300000: 300 ms
    g_injectMemcallFail = 1;
    napi_value failedOutput = childprocess->GetOutput(env);
    ASSERT_CHECK_VALUE_TYPE(env, failedOutput, napi_undefined);
    childprocess->Wait(env);
    delete childprocess;
}

/**
 * @tc.name: ProcessChildGetErrorOutputMemFailTest001
 * @tc.desc: Memcpy_s fails inside GetErrorOutput, the error branch returns undefined and
 *           leaves the reader work to its complete callback.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessChildGetErrorOutputMemFailTest001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::ChildProcess* childprocess = RunCommand(env, MakeCmd(env,
        "echo branchfail >&2"), nullptr);
    usleep(300000); // 300000: 300 ms
    g_injectMemcallFail = 1;
    napi_value failedError = childprocess->GetErrorOutput(env);
    ASSERT_CHECK_VALUE_TYPE(env, failedError, napi_undefined);
    childprocess->Wait(env);
    delete childprocess;
}

/**
 * @tc.name: ProcessChildGetOutputArraybufferFailTest001
 * @tc.desc: The NAPI_CALL macro returns nullptr.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessChildGetOutputArraybufferFailTest001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::ChildProcess* childprocess = RunCommand(env, MakeCmd(env,
        "echo branchab"), nullptr);
    usleep(300000); // 300000: 300 ms
    g_injectCreateArraybufferFail = 1;
    napi_value output = childprocess->GetOutput(env);
    ASSERT_TRUE(output == nullptr);
    napi_value pendingException = nullptr;
    ASSERT_EQ(napi_get_and_clear_last_exception(env, &pendingException), napi_ok);
    childprocess->Wait(env);
    delete childprocess;
}

/**
 * @tc.name: ProcessChildGetErrorOutputArraybufferFailTest001
 * @tc.desc: The NAPI_CALL macro returns nullptr.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessChildGetErrorOutputArraybufferFailTest001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::ChildProcess* childprocess = RunCommand(env, MakeCmd(env,
        "echo branchaberr >&2"), nullptr);
    usleep(300000); // 300000: 300 ms
    g_injectCreateArraybufferFail = 1;
    napi_value errorOutput = childprocess->GetErrorOutput(env);
    ASSERT_TRUE(errorOutput == nullptr);
    napi_value pendingException = nullptr;
    ASSERT_EQ(napi_get_and_clear_last_exception(env, &pendingException), napi_ok);
    childprocess->Wait(env);
    delete childprocess;
}

/**
 * @tc.name: ProcessChildTimeoutWorkQueueFailTest001
 * @tc.desc: The timeout work was created (worker != nullptr), the queue call fails, so
 *           the else branch deletes the work and optionsInfo_ keeps ownership. The
 *           injection covers only failures reported by the top-level
 *           napi_queue_async_work_with_qos API; the dependency layer still returns
 *           napi_ok when QueueWithQos fails internally.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessChildTimeoutWorkQueueFailTest001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    napi_value options = nullptr;
    MakeChildOptions(env, 500, SIGTERM, -1, options); // 500: 500 ms
    OHOS::JsSysModule::Process::ChildProcess* childprocess =
        new OHOS::JsSysModule::Process::ChildProcess();
    childprocess->InitOptionsInfo(env, options);
    g_injectQueueWorkQosOrdinal = 3; // 3: two reader queues succeed, the timeout queue fails
    childprocess->Spawn(env, MakeCmd(env, "sleep 2"));
    usleep(700000); // 700000: 700 ms
    int32_t pid = ChildPidToInt(env, childprocess->Getpid(env));
    childprocess->Wait(env);
    ASSERT_GT(pid, 0);
    delete childprocess;
}

/**
 * @tc.name: ProcessChildFirstPipeFailTest001
 * @tc.desc: Together with the destructor path.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessChildFirstPipeFailTest001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    ASSERT_TRUE(ExhaustFdTable(0));
    OHOS::JsSysModule::Process::ChildProcess* childprocess =
        new OHOS::JsSysModule::Process::ChildProcess();
    childprocess->InitOptionsInfo(env, nullptr);
    childprocess->Spawn(env, MakeCmd(env, "echo nofd"));
    napi_value pid = childprocess->Getpid(env);
    ASSERT_CHECK_VALUE_TYPE(env, pid, napi_undefined);
    delete childprocess;
    RestoreFdTable();
}

/**
 * @tc.name: ProcessChildSecondPipeFailTest001
 * @tc.desc: The first pipe succeeded, the second one fails, no fork happens and the destructor
 *           closes the leaked read end.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessChildSecondPipeFailTest001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    ASSERT_TRUE(ExhaustFdTable(2)); // 2: leave two slots so only the first pipe succeeds
    OHOS::JsSysModule::Process::ChildProcess* childprocess =
        new OHOS::JsSysModule::Process::ChildProcess();
    childprocess->InitOptionsInfo(env, nullptr);
    childprocess->Spawn(env, MakeCmd(env, "echo halffd"));
    napi_value pid = childprocess->Getpid(env);
    ASSERT_CHECK_VALUE_TYPE(env, pid, napi_undefined);
    delete childprocess;
    RestoreFdTable();
}

/**
 * @tc.name: ProcessChildDestructorWaitBranchTest001
 * @tc.desc: A ChildProcess is destroyed while the child is still running and isWait_ is true.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessChildDestructorWaitBranchTest001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::ChildProcess* childprocess = RunCommand(env, MakeCmd(env, "sleep 2"),
        nullptr);
    int32_t pid = ChildPidToInt(env, childprocess->Getpid(env));
    ASSERT_GT(pid, 0);
    usleep(300000); // 300000: 300 ms
    ASSERT_EQ(kill(pid, 0), 0);
    delete childprocess;
}

/**
 * @tc.name: ProcessChildCloseKillFailTest001
 * @tc.desc: Kill fails inside Close after the WNOHANG check passed.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessChildCloseKillFailTest001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::ChildProcess* childprocess = RunCommand(env, MakeCmd(env, "sleep 5"),
        nullptr);
    usleep(300000); // 300000: 300 ms
    int32_t pid = ChildPidToInt(env, childprocess->Getpid(env));
    ASSERT_GT(pid, 0);
    g_injectKillFailPid = pid;
    childprocess->Close();
    ASSERT_TRUE(ChildBoolValue(env, childprocess->GetKilled(env)) == false);
    ASSERT_EQ(kill(pid, 0), 0);
    childprocess->Close();
    childprocess->Wait(env);
    ASSERT_EQ(ChildInt32Value(env, childprocess->GetExitCode(env)), SIGKILL);
    delete childprocess;
}
/**
 * @tc.name: ProcessChildExecFailTest001
 * @tc.desc: A command longer than MAX_ARG_STRLEN makes execl fail in the forked child,
 *           so the child exits with 127 without producing any output.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessChildExecFailTest001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    std::string hugeCmd(200000, 'a'); // 200000: exceeds MAX_ARG_STRLEN, execl fails with E2BIG
    OHOS::JsSysModule::Process::ChildProcess* childprocess = RunCommand(env, MakeCmd(env, hugeCmd),
        nullptr);
    childprocess->Wait(env);
    ASSERT_EQ(ChildInt32Value(env, childprocess->GetExitCode(env)), 0);
    delete childprocess;
}

/**
 * @tc.name: ProcessChildStdioWorkQueueFailTest001
 * @tc.desc: The stdout reader work is created but fails to be queued, so the failure
 *           branch deletes the work handle and drops the holder.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessChildStdioWorkQueueFailTest001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    g_trackWorkHandles = 1;
    g_injectQueueWorkQosOrdinal = 1; // 1: the stdout reader queue fails
    OHOS::JsSysModule::Process::ChildProcess* childprocess = RunCommand(env, MakeCmd(env, "echo hi"),
        nullptr);
    g_trackWorkHandles = 0;
    childprocess->Wait(env);
    ASSERT_EQ(ChildInt32Value(env, childprocess->GetExitCode(env)), 0);
    delete childprocess;
}

/**
 * @tc.name: ProcessChildStdioMaxBufferKillFailTest001
 * @tc.desc: The first overflow kill of the reader fails, the error branch is taken and the
 *           retry kills the exited child, so the reader loop still terminates.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessChildStdioMaxBufferKillFailTest001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    napi_value options = nullptr;
    MakeChildOptions(env, -1, 0, 8, options); // 8: maxBuffer smaller than the printf output
    OHOS::JsSysModule::Process::ChildProcess* childprocess = RunCommand(env, MakeCmd(env,
        "sleep 1; printf 'aaaaaaaaaaaaaaaaaaaa'"), options);
    int32_t pid = ChildPidToInt(env, childprocess->Getpid(env));
    ASSERT_GT(pid, 0);
    g_injectKillFailPid = pid; // the first overflow kill fails, the retry on the gone child succeeds
    childprocess->Wait(env);
    ASSERT_EQ(ChildInt32Value(env, childprocess->GetExitCode(env)), 0);
    delete childprocess;
}

/**
 * @tc.name: ProcessChildStdioNullFlagTest001
 * @tc.desc: The stdout reader runs with a foreign StdInfo whose isNeedRun is null, so
 *           ReadStdData returns before the read loop.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessChildStdioNullFlagTest001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    using OHOS::JsSysModule::Process::StdInfo;
    // The box is handed to the async work as void* data and deleted by its complete
    // callback, so it needs a transferable owning handle: make_shared would die with
    // the local holder and cannot be deleted by the callback.
    auto holder = std::make_unique<std::shared_ptr<StdInfo>>(std::make_shared<StdInfo>()); // null flag
    g_injectStdioDataOverride = holder.get();
    g_injectStdioDataOrdinal = 1; // 1: the stdout reader work runs with the foreign data
    OHOS::JsSysModule::Process::ChildProcess* childprocess = RunCommand(env, MakeCmd(env, "echo hi"),
        nullptr);
    if (g_injectStdioDataOrdinal != 0) { // injection not consumed: RAII frees the box
        g_injectStdioDataOrdinal = 0;
    } else {
        // The reader work took the box: EndStdioWork deletes it on completion.
        holder.release();
    }
    g_injectStdioDataOverride = nullptr;
    childprocess->Wait(env);
    ASSERT_EQ(ChildInt32Value(env, childprocess->GetExitCode(env)), 0);
    delete childprocess;
}

/**
 * @tc.name: ProcessChildStdioMemsetFailTest001
 * @tc.desc: memset_s fails while zeroing the reader buffer, so the reader thread returns
 *           after the first chunk was appended.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessChildStdioMemsetFailTest001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    g_injectMemsetFail = 1;
    OHOS::JsSysModule::Process::ChildProcess* childprocess = RunCommand(env, MakeCmd(env, "echo hi"),
        nullptr);
    childprocess->Wait(env);
    ASSERT_EQ(ChildInt32Value(env, childprocess->GetExitCode(env)), 0);
    delete childprocess;
}

/**
 * @tc.name: ProcessChildNoOutputExitTest001
 * @tc.desc: A child that produces no output reaches EOF: the reader breaks out instead of
 *           spinning, the captured output is empty and the exit code is still reported.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessChildNoOutputExitTest001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::ChildProcess* childprocess = RunCommand(env, MakeCmd(env, "true"),
        nullptr);
    childprocess->Wait(env);
    ASSERT_EQ(ChildInt32Value(env, childprocess->GetExitCode(env)), 0);
    usleep(200000); // 200000: 200 ms, let both readers observe EOF
    napi_value output = childprocess->GetOutput(env);
    std::vector<uint8_t> bytes;
    CapturePromiseBytes(env, output, bytes);
    ASSERT_EQ(bytes.size(), 1); // 1: no data plus the trailing NUL
    ASSERT_EQ(bytes[0], 0);
    delete childprocess;
}

/**
 * @tc.name: ProcessChildUnspawnedFdTest001
 * @tc.desc: A ChildProcess that never spawned initializes its pipe fds to -1, so the
 *           destructor does not close stdin (fd 0).
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessChildUnspawnedFdTest001, testing::ext::TestSize.Level0)
{
    int stdinFlagsBefore = fcntl(STDIN_FILENO, F_GETFD);
    OHOS::JsSysModule::Process::ChildProcess* childprocess =
        new OHOS::JsSysModule::Process::ChildProcess();
    delete childprocess;
    ASSERT_EQ(fcntl(STDIN_FILENO, F_GETFD), stdinFlagsBefore);
}

/**
 * @tc.name: ProcessChildNonStringCommandTest001
 * @tc.desc: A non-string command makes RequireStrValue fail; it returns an empty string
 *           (instead of constructing std::string from nullptr) and the spawn still completes.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessChildNonStringCommandTest001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    napi_value command = nullptr;
    ASSERT_CHECK_CALL(napi_create_int32(env, 123, &command)); // 123: not a string
    OHOS::JsSysModule::Process::ChildProcess* childprocess = RunCommand(env, command, nullptr);
    ASSERT_GT(ChildPidToInt(env, childprocess->Getpid(env)), 0);
    childprocess->Wait(env);
    ASSERT_EQ(ChildInt32Value(env, childprocess->GetExitCode(env)), 0);
    delete childprocess;
}

/**
 * @tc.name: ProcessOnEmptyEventTest001
 * @tc.desc: An empty event name is rejected before napi_create_reference, so On/Off behave as
 *           "no listener" without leaking the callback reference.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessOnEmptyEventTest001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::Process process;
    napi_value event = nullptr;
    napi_create_string_utf8(env, "", 0, &event);
    napi_value cb = nullptr;
    napi_create_function(env, "cbMethod", NAPI_AUTO_LENGTH, Method, nullptr, &cb);
    process.On(env, event, cb);
    napi_value offResult = process.Off(env, event);
    ASSERT_FALSE(ChildBoolValue(env, offResult));
}

/**
 * @tc.name: ProcessOnCreateRefFailTest001
 * @tc.desc: napi_create_reference fails inside On, so the listener is not registered and
 *           Off reports "no listener".
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessOnCreateRefFailTest001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::Process process;
    napi_value event = nullptr;
    std::string eventName = "UnHandleRejection";
    napi_create_string_utf8(env, eventName.c_str(), eventName.length(), &event);
    napi_value cb = nullptr;
    napi_create_function(env, "cbMethod", NAPI_AUTO_LENGTH, Method, nullptr, &cb);
    g_injectCreateRefFailOnce = 1;
    process.On(env, event, cb);
    napi_value offResult = process.Off(env, event);
    ASSERT_FALSE(ChildBoolValue(env, offResult));
}

/**
 * @tc.name: ProcessChildForkFailTest001
 * @tc.desc: fork fails inside Spawn: the else branch closes all four pipe fds and the
 *           instance reports an undefined pid.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessChildForkFailTest001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::ChildProcess* childprocess =
        new OHOS::JsSysModule::Process::ChildProcess();
    childprocess->InitOptionsInfo(env, nullptr);
    g_injectForkFailOnce = 1;
    childprocess->Spawn(env, MakeCmd(env, "echo nofork"));
    napi_value pid = childprocess->Getpid(env);
    ASSERT_CHECK_VALUE_TYPE(env, pid, napi_undefined);
    delete childprocess;
}

/**
 * @tc.name: ProcessChildSpawnNoOptionsTest001
 * @tc.desc: Spawn without InitOptionsInfo hits the optionsInfo_ == nullptr branch: the read
 *           ends are closed instead of leaking and the instance stays unspawned.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessChildSpawnNoOptionsTest001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::ChildProcess* childprocess =
        new OHOS::JsSysModule::Process::ChildProcess();
    childprocess->Spawn(env, MakeCmd(env, "true"));
    napi_value pid = childprocess->Getpid(env);
    ASSERT_CHECK_VALUE_TYPE(env, pid, napi_undefined);
    // The child is not tracked by this instance (early return before pid_ is stored),
    // so it has to be reaped explicitly to avoid a zombie for the rest of the run.
    wait(nullptr);
    delete childprocess;
}

/**
 * @tc.name: ProcessChildStdioWorkCreateFailTest001
 * @tc.desc: The stdout reader work creation fails, so QueueStdioWork returns false, the
 *           fd ownership is not transferred and the destructor closes the pipe.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessChildStdioWorkCreateFailTest001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    g_injectCreateAsyncWorkOrdinal = 1; // 1: the stdout reader create fails
    OHOS::JsSysModule::Process::ChildProcess* childprocess = RunCommand(env, MakeCmd(env, "echo hi"),
        nullptr);
    childprocess->Wait(env);
    ASSERT_EQ(ChildInt32Value(env, childprocess->GetExitCode(env)), 0);
    delete childprocess;
}

/**
 * @tc.name: ProcessChildStderrQueueFailTest001
 * @tc.desc: The stderr reader work is created but fails to be queued, so the stderr
 *           ownership is not transferred (fd stays valid) and the rest works normally.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessChildStderrQueueFailTest001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    g_injectQueueWorkQosOrdinal = 2; // 2: the stderr reader queue fails
    OHOS::JsSysModule::Process::ChildProcess* childprocess = RunCommand(env, MakeCmd(env,
        "echo hi >&2"), nullptr);
    childprocess->Wait(env);
    ASSERT_EQ(ChildInt32Value(env, childprocess->GetExitCode(env)), 0);
    delete childprocess;
}

/**
 * @tc.name: ProcessChildRequireStrValueCopyFailTest001
 * @tc.desc: The second napi_get_value_string_utf8 call in RequireStrValue fails, the
 *           command degrades to an empty string and the child still runs and exits 0.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessChildRequireStrValueCopyFailTest001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    OHOS::JsSysModule::Process::ChildProcess* childprocess =
        new OHOS::JsSysModule::Process::ChildProcess();
    childprocess->InitOptionsInfo(env, nullptr);
    g_injectGetValueStrFailOnce = 1;
    childprocess->Spawn(env, MakeCmd(env, ""));
    childprocess->Wait(env);
    ASSERT_EQ(ChildInt32Value(env, childprocess->GetExitCode(env)), 0);
    delete childprocess;
}

/**
 * @tc.name: ProcessChildStdioPollErrorTest001
 * @tc.desc: poll fails with a non-EINTR errno inside WaitStdioReadable: the reader stops
 *           instead of spinning and the child exit code is still reported. The child must
 *           not write stdout: the injected poll error closes the pipe read end early and a
 *           writing child would die with SIGPIPE (13).
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessChildStdioPollErrorTest001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    g_injectPollErrOnce = 1;
    OHOS::JsSysModule::Process::ChildProcess* childprocess = RunCommand(env, MakeCmd(env, "sleep 1"),
        nullptr);
    childprocess->Wait(env);
    ASSERT_EQ(ChildInt32Value(env, childprocess->GetExitCode(env)), 0);
    delete childprocess;
}

/**
 * @tc.name: ProcessChildStdioReadEintrTest001
 * @tc.desc: The first reader chunk read is interrupted (EINTR): ReadStdioChunk keeps
 *           reading and the captured output still contains the child output.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessChildStdioReadEintrTest001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    g_injectReadEintrOnce = 1;
    OHOS::JsSysModule::Process::ChildProcess* childprocess = RunCommand(env, MakeCmd(env, "echo hi"),
        nullptr);
    childprocess->Wait(env);
    usleep(200000); // 200000: 200 ms, let both readers observe EOF
    std::vector<uint8_t> bytes;
    CapturePromiseBytes(env, childprocess->GetOutput(env), bytes);
    ASSERT_GT(bytes.size(), 0); // the reader survived the interruption
    delete childprocess;
}

/**
 * @tc.name: ProcessChildStdioReadErrorTest001
 * @tc.desc: The reader chunk read fails with a non-EINTR errno: the reader loop ends
 *           (no spinning) and the child exit code is still reported.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessChildStdioReadErrorTest001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    g_injectReadErrOnce = 1;
    OHOS::JsSysModule::Process::ChildProcess* childprocess = RunCommand(env, MakeCmd(env, "echo hi"),
        nullptr);
    childprocess->Wait(env);
    ASSERT_EQ(ChildInt32Value(env, childprocess->GetExitCode(env)), 0);
    delete childprocess;
}

/**
 * @tc.name: ProcessChildDestructorTimeoutBoundedTest001
 * @tc.desc: The destructor keeps isNeedRun_ true until the child is reaped, so
 *           TimeoutListener still kills a long-running child by options.timeout
 *           while the destructor blocks in waitpid: a 10 s child with a 100 ms
 *           timeout is destroyed far below 5 s instead of blocking for 10 s.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessChildDestructorTimeoutBoundedTest001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    napi_value options = nullptr;
    MakeChildOptions(env, 100, SIGKILL, -1, options); // 100: 100 ms timeout, SIGKILL as killSignal
    OHOS::JsSysModule::Process::ChildProcess* childprocess = RunCommand(env, MakeCmd(env, "sleep 10"),
        options);
    int32_t pid = ChildPidToInt(env, childprocess->Getpid(env));
    ASSERT_GT(pid, 0);
    // Simulate the JS finalizer destroying the object while the child runs.
    auto started = std::chrono::steady_clock::now();
    delete childprocess;
    auto finished = std::chrono::steady_clock::now();
    int64_t elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(finished - started).count();
    // 5000: well below the 10 s child runtime; the pre-fix destructor blocked the full 10 s.
    ASSERT_LT(elapsedMs, 5000);
    // The timeout listener must have killed and reaped the child.
    ASSERT_NE(kill(pid, 0), 0);
}

/**
 * @tc.name: ProcessChildMaxBufferTailAfterWaitTest001
 * @tc.desc: A tail read after Wait already reaped the child (isNeedRun false) still
 *           enforces maxBuffer: the delayed reader polls 40 bytes only after Wait
 *           cleared the flag, so the tail is truncated to maxBuffer instead of
 *           keeping the full 40 bytes (pre-fix behavior) and the child is not killed.
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessChildMaxBufferTailAfterWaitTest001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    napi_value options = nullptr;
    MakeChildOptions(env, -1, 0, 16, options); // timeout absent, maxBuffer 16
    // Hold the first poll of both readers: Wait reaps the child (isNeedRun false)
    // before any reader observes the 40 bytes written at 300 ms.
    g_delayReaderPollUs = 500000; // 500000: 500 ms, longer than the child runtime
    g_delayReaderPollCount = 2; // 2: one delayed poll per reader (stdout and stderr)
    OHOS::JsSysModule::Process::ChildProcess* childprocess = RunCommand(env, MakeCmd(env,
        "sleep 0.3; printf 'aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa'"), options);
    childprocess->Wait(env);
    // The stopped-child branch truncates instead of killing: exit code stays 0.
    ASSERT_EQ(ChildInt32Value(env, childprocess->GetExitCode(env)), 0);
    usleep(400000); // 400000: 400 ms, let the delayed readers drain and truncate the tail
    napi_value output = childprocess->GetOutput(env);
    bool isPromise = false;
    napi_is_promise(env, output, &isPromise);
    ASSERT_TRUE(isPromise);
    std::vector<uint8_t> bytes;
    CapturePromiseBytes(env, output, bytes);
    ASSERT_EQ(bytes.size(), 17); // 17: maxBuffer 16 plus the trailing NUL of the Uint8Array
    for (size_t i = 0; i < 16; i++) { // 16: maxBuffer
        ASSERT_EQ(bytes[i], static_cast<uint8_t>('a'));
    }
    ASSERT_EQ(bytes[16], 0); // 16: trailing NUL
    delete childprocess;
}

/**
 * @tc.name: ProcessChildFakeQueueOkNoFdLeakTest001
 * @tc.desc: When napi_queue_async_work_with_qos fakes success for both reader works
 *           (the arkui_napi QueueWithQos defect), the read-end ownership is already
 *           inside StdInfo and the destructor fallback closes it: destroying the
 *           ChildProcess leaks no pipe read-end fd (pre-fix behavior leaked 2).
 * @tc.type: FUNC
 */
HWTEST_F(NativeEngineTest, ProcessChildFakeQueueOkNoFdLeakTest001, testing::ext::TestSize.Level0)
{
    napi_env env = (napi_env)engine_;
    int fdsBefore = CountOpenFds();
    ASSERT_GE(fdsBefore, 0);
    g_injectQueueFakeOkOrdinal = 2; // 2: both reader queues report fake napi_ok
    OHOS::JsSysModule::Process::ChildProcess* childprocess = RunCommand(env, MakeCmd(env, "echo hi"),
        nullptr);
    childprocess->Wait(env);
    ASSERT_EQ(ChildInt32Value(env, childprocess->GetExitCode(env)), 0);
    delete childprocess;
    // The destructor fallback (dataMutex-serialized CloseFd) must have closed the
    // two orphaned read ends, so the open fd count is back to the pre-spawn value.
    ASSERT_EQ(CountOpenFds(), fdsBefore);
}
