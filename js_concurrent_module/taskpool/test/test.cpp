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

#include "test.h"

#include <atomic>
#include <cerrno>
#include <chrono>
#include <memory>
#include <thread>

#include "async_runner.h"
#include "napi/native_api.h"
#include "napi/native_node_api.h"
#include "sequence_runner.h"
#include "sequence_runner_manager.h"
#include "task.h"
#include "task_group.h"
#include "task_group_manager.h"
#include "task_manager.h"
#include "taskpool.h"
#include "utils.h"
#include "uv.h"
#include "worker.h"

namespace Commonlibrary::Concurrent::TaskPoolModule {

static constexpr uint32_t MAX_TIMEOUT_TIME = 600000;
static constexpr uint32_t FINSHED_TASK = 5;
static constexpr uint32_t TASK_NUMS = 7;
static constexpr uint64_t UINT64_ZERO = 0;
static constexpr uint32_t UINT32_ZERO = 0;
static constexpr uint32_t UINT32_ONE = 1;
static constexpr size_t SIZE_TWO = 2;
static constexpr size_t SIZE_THREE = 3;
static constexpr uint32_t MAX_UINT32_T = 0xFFFFFFFF;
static constexpr uint64_t MAX_LOG_COUNT = 50000;

napi_ref CreateReference(napi_env env)
{
    napi_value obj = NapiHelper::CreateObject(env);
    return NapiHelper::CreateReference(env, obj, 1);
}

napi_value SendableUtils::CreateSendableClass(napi_env env)
{
    auto constructor = [](napi_env env, napi_callback_info info) -> napi_value {
        napi_value thisVar = nullptr;
        napi_get_cb_info(env, info, nullptr, nullptr, &thisVar, nullptr);
        return thisVar;
    };

    napi_property_descriptor props[] = {
        DECLARE_NAPI_FUNCTION("foo", Foo),
        DECLARE_NAPI_FUNCTION("bar", Bar),
    };

    napi_value sendableClass = nullptr;
    napi_define_sendable_class(env, "SendableClass", NAPI_AUTO_LENGTH, constructor, nullptr,
                               sizeof(props) / sizeof(props[0]), props, nullptr, &sendableClass);
    return sendableClass;
}

napi_value SendableUtils::CreateSendableInstance(napi_env env)
{
    napi_value cls = SendableUtils::CreateSendableClass(env);
    napi_value instance = nullptr;
    napi_new_instance(env, cls, 0, nullptr, &instance);
    return instance;
}

napi_value SendableUtils::Foo(napi_env env, napi_callback_info info)
{
    return nullptr;
}

napi_value SendableUtils::Bar(napi_env env, napi_callback_info info)
{
    return nullptr;
}

napi_value NativeEngineTest::IsConcurrent(napi_env env, napi_value argv[], size_t argc)
{
    std::string funcName = "IsConcurrent";
    napi_value cb = nullptr;
    napi_value result = nullptr;
    napi_create_function(env, funcName.c_str(), funcName.size(), TaskPool::IsConcurrent, nullptr, &cb);
    napi_call_function(env, nullptr, cb, argc, argv, &result);
    return result;
}

napi_value NativeEngineTest::GetTaskPoolInfo(napi_env env, napi_value argv[], size_t argc)
{
    std::string funcName = "GetTaskPoolInfo";
    napi_value cb = nullptr;
    napi_value result = nullptr;
    napi_create_function(env, funcName.c_str(), funcName.size(), TaskPool::GetTaskPoolInfo, nullptr, &cb);
    napi_call_function(env, nullptr, cb, argc, argv, &result);
    return result;
}

napi_value NativeEngineTest::TerminateTask(napi_env env, napi_value argv[], size_t argc)
{
    std::string funcName = "TerminateTask";
    napi_value cb = nullptr;
    napi_value result = nullptr;
    napi_create_function(env, funcName.c_str(), funcName.size(), TaskPool::TerminateTask, nullptr, &cb);
    napi_call_function(env, nullptr, cb, argc, argv, &result);
    return result;
}

napi_value NativeEngineTest::Execute(napi_env env, napi_value argv[], size_t argc)
{
    std::string funcName = "Execute";
    napi_value cb = nullptr;
    napi_value result = nullptr;
    napi_create_function(env, funcName.c_str(), funcName.size(), TaskPool::Execute, nullptr, &cb);
    napi_call_function(env, nullptr, cb, argc, argv, &result);
    return result;
}

napi_value NativeEngineTest::ExecuteDelayed(napi_env env, napi_value argv[], size_t argc)
{
    std::string funcName = "ExecuteDelayed";
    napi_value cb = nullptr;
    napi_value result = nullptr;
    napi_create_function(env, funcName.c_str(), funcName.size(), TaskPool::ExecuteDelayed, nullptr, &cb);
    napi_call_function(env, nullptr, cb, argc, argv, &result);
    return result;
}

napi_value NativeEngineTest::Cancel(napi_env env, napi_value argv[], size_t argc)
{
    std::string funcName = "Cancel";
    napi_value cb = nullptr;
    napi_value result = nullptr;
    napi_create_function(env, funcName.c_str(), funcName.size(), TaskPool::Cancel, nullptr, &cb);
    napi_call_function(env, nullptr, cb, argc, argv, &result);
    return result;
}

void NativeEngineTest::TaskGroupDestructor(napi_env env, void* data)
{
    void* hint = nullptr;
    TaskGroup::TaskGroupDestructor(env, data, hint);
}

void NativeEngineTest::RunnerDestructor(napi_env env, void* data)
{
    void* hint = nullptr;
    BaseRunner::RunnerDestructor(env, data, hint);
}

napi_value NativeEngineTest::ExecutePeriodically(napi_env env, napi_value argv[], size_t argc)
{
    std::string funcName = "ExecutePeriodically";
    napi_value cb = nullptr;
    napi_value result = nullptr;
    napi_create_function(env, funcName.c_str(), funcName.size(), TaskPool::ExecutePeriodically, nullptr, &cb);
    napi_call_function(env, nullptr, cb, argc, argv, &result);
    return result;
}

napi_value NativeEngineTest::ExecuteGroup(napi_env env, napi_value taskGroup, uint32_t timeout)
{
    return TaskPool::ExecuteGroup(env, taskGroup, Priority::DEFAULT, timeout);
}

void NativeEngineTest::DelayTask(uv_timer_t* handle)
{
    TaskPool::DelayTask(handle);
}

void NativeEngineTest::PeriodicTaskCallback(uv_timer_t* handle)
{
    TaskPool::PeriodicTaskCallback(handle);
}

void NativeEngineTest::UpdateGroupInfoByResult(napi_env env, uv_timer_t* handle, napi_value res, bool success)
{
    Task* task = reinterpret_cast<Task*>(handle->data);
    TaskPool::UpdateGroupInfoByResult(env, task, res, success);
}

void NativeEngineTest::TryTriggerExpand()
{
    TaskManager& taskManager = TaskManager::GetInstance();
    // Temporarily force the flag off so the call takes the safe fallback
    // branch; restore the previous value afterwards so the flag keeps
    // reflecting whether dispatchHandle_ was really initialized (leaving it
    // unconditionally true makes later uv_async_send(nullptr) calls crash).
    bool handleInited = taskManager.isHandleInited_;
    taskManager.isHandleInited_ = false;
    taskManager.TryTriggerExpand();
    taskManager.isHandleInited_ = handleInited;
    taskManager.needChecking_ = false;
}

void NativeEngineTest::CheckForBlockedWorkers(napi_env env)
{
    Worker* worker = reinterpret_cast<Worker*>(WorkerConstructor(env));
    worker->workerEnv_ = nullptr;
    TaskManager& taskManager = TaskManager::GetInstance();
    taskManager.workers_.clear();
    taskManager.workers_.insert(worker);
    taskManager.GetThreadInfos(env);

    worker->workerEnv_ = env;
    worker->state_ = WorkerState::RUNNING;
    worker->startTime_ = ConcurrentHelper::GetMilliseconds() - MAX_TIMEOUT_TIME;
    worker->idleState_ = true;
    taskManager.CheckForBlockedWorkers();

    worker->state_ = WorkerState::RUNNING;
    worker->startTime_ = ConcurrentHelper::GetMilliseconds() - MAX_TIMEOUT_TIME;
    worker->idleState_ = false;
    worker->hasLongTask_ = true;
    taskManager.CheckForBlockedWorkers();

    worker->state_ = WorkerState::RUNNING;
    worker->startTime_ = ConcurrentHelper::GetMilliseconds() - MAX_TIMEOUT_TIME;
    worker->idleState_ = false;
    worker->hasLongTask_ = false;
    taskManager.idleWorkers_.insert(worker);
    taskManager.CheckForBlockedWorkers();
    taskManager.timeoutWorkers_.clear();
    taskManager.workers_.clear();
    taskManager.idleWorkers_.clear();
}

void NativeEngineTest::foo(const uv_async_t* req)
{
    return;
}

void NativeEngineTest::TriggerShrink(napi_env env)
{
    uint32_t step = 1;
    TaskManager& taskManager = TaskManager::GetInstance();
    taskManager.idleWorkers_.clear();
    Worker* worker = reinterpret_cast<Worker*>(WorkerConstructor(env));
    worker->workerEnv_ = env;
    taskManager.idleWorkers_.insert(worker);

    taskManager.freeList_.emplace_back(worker);
    worker->state_ = WorkerState::RUNNING;
    taskManager.TriggerShrink(step);

    taskManager.idleWorkers_.clear();
    taskManager.idleWorkers_.insert(worker);
    taskManager.freeList_.emplace_back(worker);
    worker->idlePoint_ = ConcurrentHelper::GetMilliseconds();
    worker->state_ = WorkerState::IDLE;
    worker->hasLongTask_ = false;
    taskManager.TriggerShrink(step);

    int32_t runningCount = worker->runningCount_;
    worker->runningCount_ = 1;
    worker->idlePoint_ = ConcurrentHelper::GetMilliseconds() - MAX_TIMEOUT_TIME;
    taskManager.TriggerShrink(step);
    worker->runningCount_ = 0;

    taskManager.idleWorkers_.clear();
    taskManager.idleWorkers_.insert(worker);
    taskManager.freeList_.emplace_back(worker);
    worker->state_ = WorkerState::IDLE;
    worker->hasLongTask_ = false;
    uv_loop_t* loop = worker->GetWorkerLoop();
    ConcurrentHelper::UvHandleInit(loop, worker->clearWorkerSignal_, NativeEngineTest::foo, worker);
    taskManager.TriggerShrink(step);
    taskManager.idleWorkers_.clear();
    taskManager.globalEnableFfrtFlag_ = false;
}

void NativeEngineTest::NotifyShrink(napi_env env)
{
    uint32_t step = 1;
    TaskManager& taskManager = TaskManager::GetInstance();
    taskManager.workers_.clear();
    taskManager.timeoutWorkers_.clear();

    Worker* worker1 = reinterpret_cast<Worker*>(WorkerConstructor(env));
    Worker* worker2 = reinterpret_cast<Worker*>(WorkerConstructor(env));
    Worker* worker3 = reinterpret_cast<Worker*>(WorkerConstructor(env));
    worker1->workerEnv_ = env;
    worker2->workerEnv_ = env;
    worker3->workerEnv_ = env;
    uv_loop_t* loop1 = worker1->GetWorkerLoop();
    ConcurrentHelper::UvHandleInit(loop1, worker1->clearWorkerSignal_, NativeEngineTest::foo, worker1);
    uv_loop_t* loop2 = worker2->GetWorkerLoop();
    ConcurrentHelper::UvHandleInit(loop2, worker2->clearWorkerSignal_, NativeEngineTest::foo, worker2);
    uv_loop_t* loop3 = worker3->GetWorkerLoop();
    ConcurrentHelper::UvHandleInit(loop3, worker3->clearWorkerSignal_, NativeEngineTest::foo, worker3);
    taskManager.workers_.insert(worker1);
    taskManager.workers_.insert(worker2);
    taskManager.timeoutWorkers_.insert(worker1);
    taskManager.timeoutWorkers_.insert(worker2);
    taskManager.NotifyShrink(step);

    taskManager.workers_.clear();
    taskManager.timeoutWorkers_.clear();
    taskManager.workers_.insert(worker1);
    taskManager.idleWorkers_.insert(nullptr);
    taskManager.NotifyShrink(step);

    taskManager.idleWorkers_.clear();
    taskManager.idleWorkers_.insert(worker2);
    worker2->hasLongTask_ = true;
    taskManager.NotifyShrink(step);

    worker2->hasLongTask_ = false;
    worker2->hasExecuted_ = true;
    taskManager.NotifyShrink(step);

    worker2->hasExecuted_ = false;
    taskManager.workers_.clear();
    taskManager.NotifyShrink(step);

    taskManager.workers_.clear();
    taskManager.workers_.insert(worker2);
    taskManager.timeoutWorkers_.insert(worker2);
    worker2->runningCount_++;
    taskManager.NotifyShrink(step);

    taskManager.workers_.insert(worker3);
    taskManager.idleWorkers_.insert(worker3);
    taskManager.NotifyShrink(step);
    worker2->runningCount_--;
    taskManager.workers_.clear();
    taskManager.timeoutWorkers_.clear();
    taskManager.idleWorkers_.clear();
}

void NativeEngineTest::TryExpand(napi_env env)
{
    TaskManager& taskManager = TaskManager::GetInstance();
    taskManager.workers_.clear();
    taskManager.timeoutWorkers_.clear();
    taskManager.idleWorkers_.clear();
    Worker* worker = reinterpret_cast<Worker*>(WorkerConstructor(env));
    worker->workerEnv_ = env;
    uv_loop_t* loop = worker->GetWorkerLoop();
    ConcurrentHelper::UvHandleInit(loop, worker->performTaskSignal_, NativeEngineTest::foo, worker);
    taskManager.idleWorkers_.insert(worker);
    taskManager.TryExpand();
    taskManager.nonIdleTaskNum_ = 1;
    taskManager.TryExpand();
    taskManager.nonIdleTaskNum_ = 0;
    taskManager.TryExpand();
    taskManager.idleWorkers_.clear();
    taskManager.suspend_ = true;
    taskManager.TryExpand();
}

void NativeEngineTest::CancelTask(napi_env env)
{
    TaskManager& taskManager = TaskManager::GetInstance();
    Task* task = new Task();
    task->taskType_ = TaskType::COMMON_TASK;
    taskManager.StoreTask(task);
    napi_value val = NapiHelper::CreateObject(env);
    napi_ref ref = NapiHelper::CreateReference(env, val, 0);
    task->taskRef_ = ref;
    task->taskState_ = ExecuteState::CANCELED;
    taskManager.CancelTask(env, task->taskId_);

    task->taskState_ = ExecuteState::TIMEOUT;
    taskManager.CancelTask(env, task->taskId_);

    task->taskState_ = ExecuteState::RUNNING;
    task->isPeriodicTask_ = true;
    taskManager.CancelTask(env, task->taskId_);

    task->isPeriodicTask_ = false;
    task->taskType_ = TaskType::SEQRUNNER_TASK;
    taskManager.CancelTask(env, task->taskId_);

    task->taskState_ = ExecuteState::FINISHED;
    taskManager.CancelTask(env, task->taskId_);

    TaskInfo* taskInfo = new TaskInfo(env);
    task->taskState_ = ExecuteState::WAITING;
    task->currentTaskInfo_ = taskInfo;
    taskManager.CancelTask(env, task->taskId_);
    taskManager.tasks_.clear();
    delete task;
}

void NativeEngineTest::NotifyWorkerIdle(napi_env env)
{
    TaskManager& taskManager = TaskManager::GetInstance();
    Task* task = new Task();
    task->taskId_ = TaskManager::GetInstance().CalculateTaskId(reinterpret_cast<uint64_t>(task));
    taskManager.taskQueues_[Priority::DEFAULT]->EnqueueTaskId(task->taskId_);
    taskManager.IncreaseTaskNum(Priority::DEFAULT);
    Worker* worker = reinterpret_cast<Worker*>(WorkerConstructor(env));
    worker->workerEnv_ = env;
    uv_loop_t* loop = worker->GetWorkerLoop();
    ConcurrentHelper::UvHandleInit(loop, worker->performTaskSignal_, NativeEngineTest::foo, worker);
    worker->state_ = WorkerState::BLOCKED;
    taskManager.NotifyWorkerIdle(worker);
    worker->state_ = WorkerState::IDLE;
    taskManager.NotifyWorkerIdle(worker);
    delete task;
}

void NativeEngineTest::EnqueueTaskId(napi_env env)
{
    TaskManager& taskManager = TaskManager::GetInstance();
    Task* task = new Task();
    taskManager.StoreTask(task);
    napi_value obj = Helper::NapiHelper::CreateObject(env);
    napi_ref callbackRef = Helper::NapiHelper::CreateReference(env, obj, 1);
    task->onEnqueuedCallBackInfo_ = new ListenerCallBackInfo(env, callbackRef, nullptr);
    taskManager.EnqueueTaskId(task->taskId_);

    taskManager.workers_.clear();
    Worker* worker = reinterpret_cast<Worker*>(WorkerConstructor(env));
    worker->state_ = WorkerState::RUNNING;
    taskManager.workers_.insert(worker);
    taskManager.IsChooseIdle();
    taskManager.workers_.clear();
    taskManager.idleWorkers_.clear();
    Helper::NapiHelper::DeleteReference(env, callbackRef);
    taskManager.EraseWaitingTaskId(task->taskId_, Priority::DEFAULT);
    delete task;
}

void NativeEngineTest::GetTaskByPriority(napi_env env)
{
    TaskManager& taskManager = TaskManager::GetInstance();
    Task* task = new Task();
    taskManager.StoreTask(task);
    ClearTaskQueue();
    auto& mediumTaskQueue = taskManager.taskQueues_[Priority::DEFAULT];
    mediumTaskQueue->EnqueueTaskId(task->taskId_);
    taskManager.IncreaseTaskNum(Priority::DEFAULT);
    std::set<uint32_t> set{task->taskId_};
    taskManager.dependTaskInfos_.emplace(task->taskId_, std::move(set));
    taskManager.GetTaskByPriority(mediumTaskQueue, Priority::DEFAULT);
    taskManager.dependTaskInfos_.clear();
    taskManager.tasks_.clear();
    delete task;
}

void NativeEngineTest::RestoreWorker(napi_env env)
{
    TaskManager& taskManager = TaskManager::GetInstance();
    Worker* worker = reinterpret_cast<Worker*>(WorkerConstructor(env));
    taskManager.suspend_ = false;
    worker->state_ = WorkerState::BLOCKED;
    taskManager.RestoreWorker(worker);

    Task* task = new Task();
    task->taskId_ = TaskManager::GetInstance().CalculateTaskId(reinterpret_cast<uint64_t>(task));
    taskManager.EnqueueTaskId(task->taskId_);
    worker->state_ = WorkerState::IDLE;
    worker->workerEnv_ = env;
    uv_loop_t* loop = worker->GetWorkerLoop();
    ConcurrentHelper::UvHandleInit(loop, worker->performTaskSignal_, NativeEngineTest::foo, worker);
    taskManager.RestoreWorker(worker);
    taskManager.EraseWaitingTaskId(task->taskId_, Priority::DEFAULT);
}

void NativeEngineTest::StoreDependentId(uint32_t taskId, uint32_t dependentId)
{
    TaskManager& taskManager = TaskManager::GetInstance();
    std::set<uint32_t> set{ dependentId };
    taskManager.dependTaskInfos_.emplace(taskId, std::move(set));
}

void NativeEngineTest::StoreDependentTaskId(uint32_t taskId, uint32_t dependentId)
{
    TaskManager& taskManager = TaskManager::GetInstance();
    std::set<uint32_t> set{ dependentId };
    taskManager.dependentTaskInfos_.emplace(taskId, std::move(set));
}

void NativeEngineTest::StoreTaskDuration(uint32_t taskId)
{
    TaskManager& taskManager = TaskManager::GetInstance();
    uint64_t durationId = taskId + MAX_TIMEOUT_TIME;
    std::pair<uint64_t, uint64_t> durationData = std::make_pair(taskId, durationId);
    taskManager.taskDurationInfos_.emplace(taskId, std::move(durationData));
}

void NativeEngineTest::InitTaskManager(napi_env env)
{
    napi_env taskEnv = nullptr;
    napi_create_runtime(env, &taskEnv);
    NativeEngine* taskEngine = reinterpret_cast<NativeEngine*>(taskEnv);
    taskEngine->MarkTaskPoolThread();
    TaskManager& taskManager = TaskManager::GetInstance();
    taskManager.globalEnableFfrtFlag_ = true;
    taskManager.InitTaskManager(taskEnv);
    taskManager.DecreaseSendDataRefCount(env, 0);
    napi_value exception = nullptr;
    napi_get_and_clear_last_exception(env, &exception);
}

void NativeEngineTest::NotifyDependencyTaskInfo(napi_env env)
{
    TaskManager& taskManager = TaskManager::GetInstance();
    Task* task = new Task();
    task->taskId_ = TaskManager::GetInstance().CalculateTaskId(reinterpret_cast<uint64_t>(task));
    task->env_ = env;
    Worker* worker = reinterpret_cast<Worker*>(WorkerConstructor(env));
    worker->workerEnv_ = env;
    task->worker_ = worker;
    uint32_t id = task->taskId_ + MAX_TIMEOUT_TIME;
    std::set<uint32_t> set{ task->taskId_, id };
    taskManager.dependentTaskInfos_.emplace(task->taskId_, std::move(set));
    taskManager.NotifyDependencyTaskInfo(task->taskId_);
    std::set<uint32_t> set1{ task->taskId_, id };
    taskManager.dependentTaskInfos_.emplace(task->taskId_, std::move(set1));
    taskManager.EnqueuePendingTaskInfo(0, Priority::DEFAULT);
    taskManager.EnqueuePendingTaskInfo(id, Priority::DEFAULT);
    taskManager.EnqueuePendingTaskInfo(task->taskId_, Priority::DEFAULT);
    taskManager.NotifyDependencyTaskInfo(task->taskId_);
    std::set<uint32_t> set2{ task->taskId_, id };
    taskManager.dependentTaskInfos_.emplace(task->taskId_, std::move(set2));
    taskManager.IsDependentByTaskId(task->taskId_);
}

void NativeEngineTest::StoreTaskDependency(napi_env env)
{
    TaskManager& taskManager = TaskManager::GetInstance();
    Task* task = new Task();
    task->taskId_ = TaskManager::GetInstance().CalculateTaskId(reinterpret_cast<uint64_t>(task));
    task->env_ = env;
    Task* task1 = new Task();
    task1->taskId_ = TaskManager::GetInstance().CalculateTaskId(reinterpret_cast<uint64_t>(task1));
    task1->env_ = env;
    Task* task2 = new Task();
    task2->taskId_ = TaskManager::GetInstance().CalculateTaskId(reinterpret_cast<uint64_t>(task2));
    task2->env_ = env;
    taskManager.dependTaskInfos_.clear();
    uint32_t id1 = task->taskId_;
    uint32_t id2 = task->taskId_ + MAX_TIMEOUT_TIME;
    uint32_t id3 = task1->taskId_;
    uint32_t id4 = task1->taskId_ + MAX_TIMEOUT_TIME;
    uint32_t id5 = task2->taskId_;
    uint32_t id6 = task2->taskId_ + MAX_TIMEOUT_TIME;
    std::set<uint32_t> set{ id2, id3 };
    taskManager.dependTaskInfos_.emplace(id1, std::move(set));
    std::set<uint32_t> taskId{ id1, id2 };
    taskManager.StoreTaskDependency(id3, taskId);
    taskManager.StoreTaskDependency(id5, taskId);
    std::set<uint32_t> set1{ id4, id5 };
    taskManager.dependTaskInfos_.emplace(id3, std::move(set1));
    taskManager.StoreTaskDependency(id1, taskId);
    std::set<uint32_t> set2{ id6 };
    std::set<uint32_t> set3{ id1 };
    taskManager.dependTaskInfos_.emplace(id5, std::move(set3));
    taskManager.StoreTaskDependency(id1, taskId);
    taskManager.dependTaskInfos_.emplace(id5, std::move(set2));
    taskManager.StoreTaskDependency(id1, taskId);
    taskManager.dependTaskInfos_.clear();
    napi_value exception = nullptr;
    napi_get_and_clear_last_exception(env, &exception);
}

void NativeEngineTest::RemoveTaskDependency(napi_env env)
{
    TaskManager& taskManager = TaskManager::GetInstance();
    Task* task = new Task();
    task->taskId_ = TaskManager::GetInstance().CalculateTaskId(reinterpret_cast<uint64_t>(task));
    uint32_t id = task->taskId_ + MAX_TIMEOUT_TIME;
    Task* task1 = new Task();
    task1->taskId_ = TaskManager::GetInstance().CalculateTaskId(reinterpret_cast<uint64_t>(task1));
    uint32_t id2 = task1->taskId_ + MAX_TIMEOUT_TIME;
    taskManager.dependTaskInfos_.clear();
    std::set<uint32_t> set{ id };
    taskManager.dependTaskInfos_.emplace(task->taskId_, std::move(set));
    taskManager.RemoveTaskDependency(task->taskId_, task1->taskId_);
    taskManager.RemoveTaskDependency(task->taskId_, id);
    std::set<uint32_t> set2{ id };
    taskManager.dependentTaskInfos_.emplace(task->taskId_, std::move(set2));
    std::set<uint32_t> dependentTaskIdSet{ task->taskId_ };
    taskManager.StoreDependentTaskInfo(dependentTaskIdSet, task1->taskId_);
    taskManager.RemoveDependentTaskInfo(task->taskId_, id2);
    taskManager.RemoveDependentTaskInfo(task->taskId_, id);
    taskManager.GetTaskDependInfoToString(task1->taskId_);
    taskManager.taskDurationInfos_.emplace(task->taskId_, std::make_pair(UINT64_ZERO, task1->taskId_));
    taskManager.StoreTaskDuration(task->taskId_, UINT64_ZERO, UINT64_ZERO);
    taskManager.GetTaskDuration(task->taskId_, "");
    taskManager.RemoveTaskDuration(task->taskId_);
}

void NativeEngineTest::ReleaseTaskData(napi_env env)
{
    TaskManager& taskManager = TaskManager::GetInstance();
    Task* task = new Task();
    task->taskType_ = TaskType::FUNCTION_TASK;
    taskManager.StoreTask(task);
    taskManager.ReleaseTaskData(env, task);
    task->taskType_ = TaskType::GROUP_FUNCTION_TASK;
    taskManager.StoreTask(task);
    taskManager.ReleaseTaskData(env, task);
    std::set<uint32_t> set{ task->taskId_ };
    taskManager.dependTaskInfos_.emplace(task->taskId_, std::move(set));
    task->taskType_ = TaskType::COMMON_TASK;
    taskManager.StoreTask(task);
    taskManager.ReleaseTaskData(env, task);
    Task* task1 = new Task();
    task1->taskId_ = TaskManager::GetInstance().CalculateTaskId(reinterpret_cast<uint64_t>(task1));
    task1->onEnqueuedCallBackInfo_ = new ListenerCallBackInfo(env, nullptr, nullptr);
    task1->onStartExecutionCallBackInfo_ = new ListenerCallBackInfo(env, nullptr, nullptr);
    task1->onExecutionFailedCallBackInfo_ = new ListenerCallBackInfo(env, nullptr, nullptr);
    task1->onExecutionSucceededCallBackInfo_ = new ListenerCallBackInfo(env, nullptr, nullptr);
    taskManager.ReleaseCallBackInfo(task1);
    Task* task2 = new Task();
    task2->taskId_ = TaskManager::GetInstance().CalculateTaskId(reinterpret_cast<uint64_t>(task2));
    task2->isMainThreadTask_ = true;
    taskManager.ReleaseCallBackInfo(task2);
    task2->isMainThreadTask_ = false;
    taskManager.ReleaseCallBackInfo(task2);
}

void NativeEngineTest::CheckTask(napi_env env)
{
    TaskManager& taskManager = TaskManager::GetInstance();
    Task* task = new Task();
    taskManager.StoreTask(task);
    Task* task1 = new Task();
    taskManager.StoreTask(task1);
    taskManager.RemoveTask(task1->taskId_);

    TaskGroupManager& groupManager = TaskGroupManager::GetInstance();
    TaskGroup* group = new TaskGroup();
    napi_value obj = NapiHelper::CreateObject(env);
    napi_ref ref = NapiHelper::CreateReference(env, obj, 1);
    group->groupRef_ = ref;
    uint64_t groupId = reinterpret_cast<uint64_t>(group);
    groupManager.StoreTaskGroup(groupId, nullptr);
    groupManager.AddTask(groupId, nullptr, task->taskId_);
    groupManager.taskGroups_.clear();
    groupManager.StoreTaskGroup(groupId, group);
    group->groupState_ = ExecuteState::CANCELED;
    groupManager.CancelGroup(env, groupId);

    group->groupState_ = ExecuteState::WAITING;
    groupManager.CancelGroup(env, groupId);

    GroupInfo* groupInfo = new GroupInfo();
    groupInfo->finishedTaskNum = FINSHED_TASK;
    group->currentGroupInfo_ = groupInfo;
    group->groupState_ = ExecuteState::NOT_FOUND;
    groupManager.CancelGroup(env, groupId);

    group->groupState_ = ExecuteState::FINISHED;
    groupManager.CancelGroup(env, groupId);

    group->groupState_ = ExecuteState::RUNNING;
    group->taskNum_ = FINSHED_TASK;
    group->taskIds_.push_back(task->taskId_);
    groupManager.CancelGroup(env, groupId);

    group->taskNum_ = TASK_NUMS;
    group->groupState_ = ExecuteState::WAITING;
    napi_value resArr;
    napi_create_array_with_length(env, group->taskIds_.size(), &resArr);
    napi_ref arrRef = NapiHelper::CreateReference(env, resArr, 1);
    groupInfo->resArr = arrRef;
    napi_value promise = NapiHelper::CreatePromise(env, &groupInfo->deferred);
    groupManager.CancelGroup(env, groupId);
}

void NativeEngineTest::CancelGroupTask(napi_env env)
{
    TaskGroupManager& groupManager = TaskGroupManager::GetInstance();
    SequenceRunnerManager& sequenceRunnerManager = SequenceRunnerManager::GetInstance();
    TaskManager& taskManager = TaskManager::GetInstance();
    TaskGroup* group = new TaskGroup();
    group->currentGroupInfo_ = new GroupInfo();
    Task* task = new Task();
    taskManager.StoreTask(task);
    task->taskState_ = ExecuteState::RUNNING;
    groupManager.CancelGroupTask(env, task->taskId_, group);
    task->taskState_ = ExecuteState::WAITING;
    groupManager.CancelGroupTask(env, task->taskId_, group);
    task->taskState_ = ExecuteState::WAITING;
    TaskInfo* taskInfo = new TaskInfo(env);
    task->currentTaskInfo_ = taskInfo;
    groupManager.CancelGroupTask(env, task->taskId_, group);

    Task* task1 = new Task();
    task1->taskId_ = TaskManager::GetInstance().CalculateTaskId(reinterpret_cast<uint64_t>(task1));
    SequenceRunner* seqRunner = new SequenceRunner();
    uint64_t seqRunnerId = reinterpret_cast<uint64_t>(seqRunner);
    sequenceRunnerManager.StoreRunner(seqRunnerId, seqRunner);
    sequenceRunnerManager.AddTaskToSeqRunner(seqRunnerId, task1);
}

void NativeEngineTest::TriggerSeqRunner(napi_env env)
{
    TaskGroupManager& groupManager = TaskGroupManager::GetInstance();
    SequenceRunnerManager& sequenceRunnerManager = SequenceRunnerManager::GetInstance();
    Task* task = new Task();
    task->taskId_ = TaskManager::GetInstance().CalculateTaskId(reinterpret_cast<uint64_t>(task));
    Task* task1 = new Task();
    task1->taskId_ = TaskManager::GetInstance().CalculateTaskId(reinterpret_cast<uint64_t>(task1));
    SequenceRunner* seqRunner = new SequenceRunner();
    uint64_t seqRunnerId = reinterpret_cast<uint64_t>(seqRunner);
    seqRunner->priority_ = Priority::DEFAULT;
    task->runnerId_ = seqRunnerId;
    sequenceRunnerManager.StoreRunner(seqRunnerId, seqRunner);
    seqRunner->isGlobalRunner_ = true;
    seqRunner->IncreaseCount();
    bool res = sequenceRunnerManager.TriggerSeqRunner(env, task);
    ASSERT_FALSE(res);
    seqRunner->currentTaskId_ = task1->taskId_;
    seqRunner->IncreaseCount();
    sequenceRunnerManager.TriggerSeqRunner(env, task);
    seqRunner->isGlobalRunner_ = false;
    seqRunner->currentTaskId_ = task->taskId_;
    seqRunner->IncreaseCount();
    sequenceRunnerManager.TriggerSeqRunner(env, task);
    seqRunner->IncreaseCount();
    task1->taskState_ = ExecuteState::CANCELED;
    task1->env_ = env;
    seqRunner->tasks_.push_back(task1);
    TaskInfo* taskInfo = new TaskInfo(env);
    task1->currentTaskInfo_ = taskInfo;
    seqRunner->currentTaskId_ = task->taskId_;
    sequenceRunnerManager.TriggerSeqRunner(env, task);
    seqRunner->refCount_ = SIZE_TWO;
    TaskInfo* taskInfo1 = new TaskInfo(env);
    task1->currentTaskInfo_ = taskInfo1;
    seqRunner->tasks_.push_back(task1);
    seqRunner->tasks_.push_back(task);
    task->taskState_ = ExecuteState::RUNNING;
    seqRunner->currentTaskId_ = task->taskId_;
    sequenceRunnerManager.TriggerSeqRunner(env, task);
}

void NativeEngineTest::UpdateGroupState(napi_env env)
{
    TaskGroupManager& groupManager = TaskGroupManager::GetInstance();
    TaskGroup* group = new TaskGroup();
    uint64_t groupId = reinterpret_cast<uint64_t>(group);
    Task* task = new Task();
    task->taskId_ = TaskManager::GetInstance().CalculateTaskId(reinterpret_cast<uint64_t>(task));
    groupManager.StoreTaskGroup(groupId, group);
    groupManager.UpdateGroupState(task->taskId_);
    group->groupState_ = ExecuteState::CANCELED;
    groupManager.UpdateGroupState(groupId);
    group->groupState_ = ExecuteState::WAITING;
    groupManager.UpdateGroupState(groupId);

    SequenceRunnerManager& runnerManager = SequenceRunnerManager::GetInstance();
    napi_value obj = NapiHelper::CreateObject(env);
    SequenceRunner* seqRunner = runnerManager.CreateOrGetGlobalRunner(env, obj, SIZE_THREE, "test", UINT32_ONE);
    seqRunner->priority_ = Priority::MEDIUM;
    runnerManager.StoreRunner(seqRunner->runnerId_, seqRunner);
    runnerManager.CreateOrGetGlobalRunner(env, obj, SIZE_TWO, "test", UINT32_ZERO);
    runnerManager.CreateOrGetGlobalRunner(env, obj, SIZE_TWO, "test", UINT32_ONE);
    NativeEngineTest::RemoveGlobalRunner("func");
    NativeEngineTest::RemoveGlobalRunner("test");
    NativeEngineTest::RemoveRunner(seqRunner->runnerId_);
}

void NativeEngineTest::ReleaseWorkerHandles(napi_env env)
{
    ExceptionScope scope(env);
    Worker* worker = reinterpret_cast<Worker*>(WorkerConstructor(env));
    napi_env workerEnv = nullptr;
    napi_create_runtime(env, &workerEnv);
    worker->workerEnv_ = workerEnv;
    NativeEngine* workerEngine = reinterpret_cast<NativeEngine*>(workerEnv);
    uv_loop_t* loop = worker->GetWorkerLoop();
    ConcurrentHelper::UvHandleInit(loop, worker->performTaskSignal_,
                                   NativeEngineTest::foo, worker);
    ConcurrentHelper::UvHandleInit(loop, worker->debuggerOnPostTaskSignal_,
                                   NativeEngineTest::foo, worker);
    ConcurrentHelper::UvHandleInit(loop, worker->clearWorkerSignal_,
                                   NativeEngineTest::foo, worker);
    uv_async_t* req = new uv_async_t;
    req->data = worker;
    Worker::ReleaseWorkerHandles(req);
}

void NativeEngineTest::DebuggerOnPostTask(napi_env env)
{
    ExceptionScope scope(env);
    Worker* worker = reinterpret_cast<Worker*>(WorkerConstructor(env));
    uv_loop_t* loop = worker->GetWorkerLoop();
    ConcurrentHelper::UvHandleInit(loop, worker->debuggerOnPostTaskSignal_,
                                   NativeEngineTest::foo, worker);
    std::function<void()> myTask = []() {
        return;
    };
    worker->DebuggerOnPostTask(std::move(myTask));
    uv_async_t* req = new uv_async_t;
    std::function<void()> myTask1 = []() {
        return;
    };
    worker->debuggerQueue_.push(myTask1);
    req->data = worker;
    worker->debuggerMutex_.unlock();
    Worker::HandleDebuggerTask(req);
    worker->workerEnv_ = nullptr;
    worker->ReleaseWorkerThreadContent();
    napi_env workerEnv = nullptr;
    napi_create_runtime(env, &workerEnv);
    worker->workerEnv_ = workerEnv;
    worker->hostEnv_ = nullptr;
    worker->state_ = WorkerState::BLOCKED;
    worker->ReleaseWorkerThreadContent();
    napi_env workerEnv1 = nullptr;
    napi_create_runtime(env, &workerEnv1);
    worker->hostEnv_ = env;
    worker->workerEnv_ = workerEnv1;
    worker->state_ = WorkerState::IDLE;
    worker->ReleaseWorkerThreadContent();
}

void NativeEngineTest::PerformTask(napi_env env, napi_value pointer)
{
    ExceptionScope scope(env);
    TaskManager& taskManager = TaskManager::GetInstance();
    Worker* worker = reinterpret_cast<Worker*>(WorkerConstructor(env));
    napi_env workerEnv = nullptr;
    napi_create_runtime(env, &workerEnv);
    worker->workerEnv_ = workerEnv;

    TaskGroup* group = new TaskGroup();
    uint64_t groupId = reinterpret_cast<uint64_t>(group);
    group->groupState_ = ExecuteState::WAITING;
    TaskGroupManager& groupManager = TaskGroupManager::GetInstance();
    groupManager.StoreTaskGroup(groupId, group);

    Task* task = nullptr;
    napi_unwrap(env, pointer, reinterpret_cast<void**>(&task));
    Priority priority = Priority::DEFAULT;
    ClearTaskQueue();
    auto& mediumTaskQueue = taskManager.taskQueues_[priority];
    mediumTaskQueue->EnqueueTaskId(task->taskId_);
    taskManager.IncreaseTaskNum(priority);

    uv_async_t* req = new uv_async_t;
    req->data = worker;
    task->taskState_ = ExecuteState::WAITING;
    task->taskType_ = TaskType::GROUP_COMMON_TASK;
    task->groupId_ = groupId;
    Worker::PerformTask(req);
    usleep(100000); // 100000: is sleep 100ms
}

void NativeEngineTest::NotifyHandleTaskResult(napi_env env)
{
    ExceptionScope scope(env);
    Worker* worker = reinterpret_cast<Worker*>(WorkerConstructor(env));
    Task* task = new Task();
    task->taskId_ = TaskManager::GetInstance().CalculateTaskId(reinterpret_cast<uint64_t>(task));
    task->env_ = worker->workerEnv_;
    uv_loop_t* loop = worker->GetWorkerLoop();
    Task* task1 = new Task();
    task1->taskId_ = TaskManager::GetInstance().CalculateTaskId(reinterpret_cast<uint64_t>(task1));
    worker->currentTaskId_.push_back(task1->taskId_);
    task->worker_ = worker;
    task->isMainThreadTask_ = true;
    task->taskRefCount_.fetch_add(1);
    TaskManager::GetInstance().StoreTask(task);
    Worker::NotifyHandleTaskResult(task);
}

void NativeEngineTest::TaskResultCallback(napi_env env)
{
    ExceptionScope scope(env);
    Worker* worker = reinterpret_cast<Worker*>(WorkerConstructor(env));
    Task* task = new Task();
    task->taskId_ = TaskManager::GetInstance().CalculateTaskId(reinterpret_cast<uint64_t>(task));
    task->env_ = env;
    task->taskRefCount_.fetch_add(1);
    task->worker_ = worker;
    task->cpuTime_ = UINT64_ZERO;
    Worker::TaskResultCallback(worker->workerEnv_, nullptr, false, reinterpret_cast<void*>(task));
    task->taskRefCount_.fetch_add(1);
    task->cpuTime_ = task->taskId_;
    Worker::TaskResultCallback(worker->workerEnv_, nullptr, true, reinterpret_cast<void*>(task));

    worker->priority_ = Priority::LOW;
    worker->ResetWorkerPriority();
    TaskManager& taskManager = TaskManager::GetInstance();
    taskManager.globalEnableFfrtFlag_ = true;
    worker->priority_ = Priority::HIGH;
    worker->ResetWorkerPriority();
    taskManager.globalEnableFfrtFlag_ = false;
    worker->state_ = WorkerState::BLOCKED;
    worker->UpdateExecutedInfo();
    worker->state_ = WorkerState::IDLE;
    worker->UpdateExecutedInfo();

    uint32_t id = task->taskId_ + MAX_TIMEOUT_TIME;
    std::unordered_set<uint32_t> set{ task->taskId_, id };
    worker->longTasksSet_ = std::move(set);
    worker->TerminateTask(task->taskId_);
}

void NativeEngineTest::HandleFunctionResult(napi_env env)
{
    ExceptionScope scope(env);
    Worker* worker = reinterpret_cast<Worker*>(WorkerConstructor(env));
    Task* task = new Task();
    task->taskId_ = TaskManager::GetInstance().CalculateTaskId(reinterpret_cast<uint64_t>(task));
    task->env_ = env;
    task->IncreaseRefCount();
    uv_loop_t* loop = NapiHelper::GetLibUV(env);
    task->worker_ = worker;
    Worker::HandleFunctionResult(env, task);
    task->IncreaseRefCount();
    Worker::HandleFunctionResult(env, task);
}

void NativeEngineTest::AddExpandingCount()
{
    TaskManager& taskManager = TaskManager::GetInstance();
    taskManager.expandingCount_++;
}

void* NativeEngineTest::WorkerConstructor(napi_env env)
{
    uint32_t sleepTime = 50000; // 50000: is sleep 50ms
    AddExpandingCount();
    Worker* worker = Worker::WorkerConstructor(env);

    usleep(sleepTime);
    uv_loop_t* loop = worker->GetWorkerLoop();
    int num = 0;
    // 100: retry up to 100 times (5s in total); creating the worker engine
    // and its loop can be slow on a loaded linux host.
    while (loop == nullptr && num < 100) { // 100: is loop 100 times
        usleep(sleepTime);
        loop = worker->GetWorkerLoop();
        num++;
    }
    if (loop != nullptr) {
        ConcurrentHelper::UvHandleInit(loop, worker->performTaskSignal_, NativeEngineTest::foo, worker);
    }
    return worker;
}

pid_t NativeEngineTest::GetWorkerTid(uv_timer_t* handle)
{
    Worker* worker = reinterpret_cast<Worker*>(handle->data);
    return worker->tid_;
}

void NativeEngineTest::WorkerPostTask(napi_env env)
{
    ExceptionScope scope(env);
    Worker* worker = reinterpret_cast<Worker*>(WorkerConstructor(env));
    std::function<void()> myTask = []() {
        return;
    };
    usleep(100000); // 100000: is sleep 100ms
    worker->CloseHandles();
    usleep(100000); // 100000: is sleep 100ms
    worker->debuggerOnPostTaskSignal_ = nullptr;
    worker->DebuggerOnPostTask(std::move(myTask));
    uv_async_t* req = new uv_async_t;
    req->data = nullptr;
    Worker::HandleDebuggerTask(req);
#if defined(ENABLE_TASKPOOL_FFRT)
    worker->IsLoopActive();
#endif
    worker->NotifyExecuteTask();
    Worker::TriggerGCCheck(nullptr);
    Worker::TriggerGCCheck(req);
    worker->NotifyTaskFinished();
    worker->PostReleaseSignal();
}

void NativeEngineTest::ResetTaskManager()
{
    TaskManager& taskManager = TaskManager::GetInstance();
    taskManager.workers_.clear();
    taskManager.idleWorkers_.clear();
    taskManager.timeoutWorkers_.clear();
    taskManager.highPrioExecuteCount_ = 0;
    taskManager.mediumPrioExecuteCount_ = 0;
}

void NativeEngineTest::CheckAndCreateAsyncRunner(napi_env env, napi_value name, napi_value runningCapacity,
                                                 napi_value waitingCapacity)
{
    napi_value thisVar = nullptr;
    AsyncRunner::CheckAndCreateAsyncRunner(env, thisVar, name, runningCapacity, waitingCapacity);
}

void NativeEngineTest::AddTasksToAsyncRunner(void* asyncData, void* taskData)
{
    AsyncRunner* async = reinterpret_cast<AsyncRunner*>(asyncData);
    Task* task = reinterpret_cast<Task*>(taskData);
    AsyncRunner::AddTasksToAsyncRunner(async, task);
}

void NativeEngineTest::RemoveGlobalRunner(std::string name)
{
    SequenceRunnerManager::GetInstance().RemoveGlobalRunner(name);
}

void NativeEngineTest::RemoveRunner(uint64_t seqId)
{
    SequenceRunnerManager::GetInstance().RemoveRunner(seqId);
}

void NativeEngineTest::StoreTaskId(Worker* worker, uint32_t taskId)
{
    auto& container = worker->currentTaskId_;
    container.push_back(taskId);
}

void NativeEngineTest::RemoveTaskId(Worker* worker, uint32_t taskId)
{
    auto& container = worker->currentTaskId_;
    auto iter = std::find(container.begin(), container.end(), taskId);
    if (iter != container.end()) {
        container.erase(iter);
    }
}

bool NativeEngineTest::FindTaskId(Worker* worker, uint32_t taskId)
{
    auto& container = worker->currentTaskId_;
    return std::find(container.begin(), container.end(), taskId) != container.end();
}

void NativeEngineTest::PerformTask(napi_env env, void* data)
{
    ClearTaskQueue();
    TaskManager& taskManager = TaskManager::GetInstance();
    Worker* worker = reinterpret_cast<Worker*>(WorkerConstructor(env));
    napi_env workerEnv = nullptr;
    napi_create_runtime(env, &workerEnv);
    worker->workerEnv_ = workerEnv;
    Task* task = reinterpret_cast<Task*>(data);
    if (task != nullptr) {
        taskManager.SetIsPerformIdle(false);
        taskManager.IncreaseTaskNum(task->asyncTaskPriority_);
        taskManager.taskQueues_[task->asyncTaskPriority_]->EnqueueTaskId(task->taskId_);
    }
    uv_async_t* req = new uv_async_t;
    req->data = worker;
    Worker::PerformTask(req);
    usleep(100000); // 100000: is sleep 100ms
}

void NativeEngineTest::GetIdleTaskByPriority(napi_env env)
{
    ClearTaskQueue();
    TaskManager& taskManager = TaskManager::GetInstance();
    Task* task = new Task();
    taskManager.StoreTask(task);
    auto& taskQueue = taskManager.taskQueues_[Priority::IDLE];
    taskQueue->EnqueueTaskId(task->taskId_);
    taskManager.IncreaseTaskNum(Priority::IDLE);
    taskManager.GetTaskByPriority(taskQueue, Priority::IDLE);
    taskManager.SetIsPerformIdle(false);
    taskManager.RemoveTask(task->taskId_);
    taskManager.tasks_.clear();
    delete task;
}

void NativeEngineTest::WorkerRunningScope(napi_env env)
{
    Worker* worker = new Worker(env);
    worker->priority_ = Priority::IDLE;
    worker->workerEnv_ = env;
    Worker::RunningScope runningScope(worker);
}

void NativeEngineTest::SetNonIdleTaskNum(uint32_t num)
{
    TaskManager& taskManager = TaskManager::GetInstance();
    taskManager.nonIdleTaskNum_ = num;
}

void NativeEngineTest::EnqueueTaskIdToQueue(void* data, bool flag)
{
    TaskManager& taskManager = TaskManager::GetInstance();
    Task* task = reinterpret_cast<Task*>(data);
    auto& taskQueue = taskManager.taskQueues_[task->asyncTaskPriority_];
    taskQueue->EnqueueTaskId(task->taskId_);
    taskManager.IncreaseTaskNum(task->asyncTaskPriority_);
    if (flag && taskQueue->EraseWaitingTaskId(task->taskId_)) {
        taskManager.DecreaseTaskNum(task->asyncTaskPriority_);
    }
}

void NativeEngineTest::DecreaseTaskNum()
{
    TaskManager& taskManager = TaskManager::GetInstance();
    taskManager.totalTaskNum_ += SIZE_TWO;
    taskManager.DecreaseTaskNum(Priority::IDLE);
    taskManager.nonIdleTaskNum_++;
    taskManager.DecreaseTaskNum(Priority::HIGH);
}

void NativeEngineTest::ResetPerformIdleState(napi_env env)
{
    Worker* worker = reinterpret_cast<Worker*>(WorkerConstructor(env));
    worker->priority_ = Priority::IDLE;
    worker->workerEnv_ = env;
    worker->ResetPerformIdleState();
}

void NativeEngineTest::SetTotalTaskNum(uint32_t num)
{
    TaskManager& taskManager = TaskManager::GetInstance();
    taskManager.totalTaskNum_ = num;
}

void NativeEngineTest::ExecuteOnReceiveDataCallback(void* resultInfo)
{
    TaskResultInfo* resInfo = reinterpret_cast<TaskResultInfo*>(resultInfo);
    TaskPool::ExecuteOnReceiveDataCallback(resInfo);
}

void NativeEngineTest::TriggerTask(void* data, bool isCancel)
{
    Task* task = reinterpret_cast<Task*>(data);
    TaskPool::TriggerTask(task, isCancel);
}

bool NativeEngineTest::GetTaskEnvAndPriority(uint32_t taskId)
{
    auto [hostEnv, priority] = TaskManager::GetInstance().GetTaskEnvAndPriority(taskId);
    if (hostEnv == nullptr) {
        return false;
    }
    return true;
}

napi_value NativeEngineTest::GetTask(napi_env env, napi_value argv[], size_t argc)
{
    std::string funcName = "GetTask";
    napi_value cb = nullptr;
    napi_value result = nullptr;
    napi_create_function(env, funcName.c_str(), funcName.size(), TaskPool::GetTask, nullptr, &cb);
    napi_call_function(env, nullptr, cb, argc, argv, &result);
    return result;
}

std::string NativeEngineTest::GetFuncNameFromError(napi_env env, napi_value error)
{
    return Worker::GetFuncNameFromError(env, error);
}

uint32_t NativeEngineTest::GetTaskIdSalt()
{
    TaskManager& taskManager = TaskManager::GetInstance();
    std::lock_guard<std::recursive_mutex> lock(taskManager.tasksMutex_);
    taskManager.taskIdSalt_ = MAX_UINT32_T;
    taskManager.IncreaseTaskIdSalt();
    return taskManager.taskIdSalt_;
}

uint64_t NativeEngineTest::CalculateTaskId(uint64_t taskId, uint32_t salt)
{
    TaskManager& taskManager = TaskManager::GetInstance();
    std::lock_guard<std::recursive_mutex> lock(taskManager.tasksMutex_);
    taskManager.taskIdSalt_ = salt;
    return taskManager.CalculateTaskId(taskId);
}

bool NativeEngineTest::SetAndTestTaskQueues()
{
    TaskManager& taskManager = TaskManager::GetInstance();
    taskManager.DealLogs(false);
    taskManager.DealLogs(true);
    napi_env env = taskManager.hostEnv_;
    taskManager.hostEnv_ = nullptr;
    taskManager.DealLogs(true);
    taskManager.hostEnv_ = env;
    return true;
}

bool NativeEngineTest::AddCountTraceForWorkerLog(bool needLog, int64_t threadNum)
{
    TaskManager::GetInstance().AddCountTraceForWorkerLog(needLog, threadNum, 1, 1);
    return true;
}

bool NativeEngineTest::TriggerTaskTimeoutTimer(napi_env env, void* data)
{
    Task* task = static_cast<Task*>(data);
    TaskPool::TriggerTaskTimeoutTimer(env, task);
    return true;
}

bool NativeEngineTest::TaskTimeoutCallback(uv_timer_t* handle)
{
    TaskPool::TaskTimeoutCallback(handle);
    return true;
}

bool NativeEngineTest::TriggerTaskGroupTimeoutTimer(napi_env env, void* data)
{
    TaskGroup* group = static_cast<TaskGroup*>(data);
    TaskPool::TriggerTaskGroupTimeoutTimer(env, group);
    return true;
}

bool NativeEngineTest::TaskGroupTimeoutCallback(uv_timer_t* handle)
{
    TaskPool::TaskGroupTimeoutCallback(handle);
    return true;
}

bool NativeEngineTest::PrintLogs(void* data)
{
    ClearTaskQueue();
    TaskManager& taskManager = TaskManager::GetInstance();
    Task* task = static_cast<Task*>(data);
    taskManager.taskQueues_[task->asyncTaskPriority_]->EnqueueTaskId(task->taskId_);
    taskManager.IncreaseTaskNum(task->asyncTaskPriority_);
    taskManager.PrintLogs(nullptr);
    taskManager.StoreTaskEnqueueTime(task->taskId_, ConcurrentHelper::GetCurrentTimeStampWithMS());
    taskManager.PrintLogs(nullptr);
    taskManager.RemoveTaskEnqueueTime(task->taskId_);
    taskManager.EraseWaitingTaskId(task->taskId_, task->asyncTaskPriority_);
    taskManager.runningTasks_.erase(task->taskId_);
    delete task;
    return true;
}

bool NativeEngineTest::PrintLogsEnd(void* data)
{
    uv_work_t* req = static_cast<uv_work_t*>(data);
    TaskManager::PrintLogsEnd(req, 1);
    return true;
}

bool NativeEngineTest::PushRunningTaskLog(void* data)
{
    Task* task = static_cast<Task*>(data);
    TaskManager& taskManager = TaskManager::GetInstance();
    taskManager.StoreTask(task);
    taskManager.GetTaskForPerform(task->taskId_);
    taskManager.runningTasks_.emplace(1, nullptr);
    taskManager.PushRunningTaskLog();
    taskManager.RemoveTask(task->taskId_);
    taskManager.runningTasks_.erase(1);
    delete task;
    return true;
}

void NativeEngineTest::TestLogMax()
{
    TaskManager& taskManager = TaskManager::GetInstance();
    taskManager.logManager_.size_ = MAX_LOG_COUNT;
    std::string message = "TestLogMax";
    taskManager.PushLogFront(message);
    taskManager.logManager_.size_ = MAX_LOG_COUNT;
    taskManager.logManager_.PushLog(message);
}

void NativeEngineTest::ClearTaskQueue()
{
    TaskManager& taskManager = TaskManager::GetInstance();
    uint32_t id = 0;
    for (size_t i = 0; i < taskManager.taskQueues_.size(); i++) {
        id = taskManager.taskQueues_[i]->DequeueTaskId();
        while (id != 0) {
            taskManager.RemoveTask(id);
            if (taskManager.nonIdleTaskNum_ > 0 && i != Priority::IDLE) {
                taskManager.nonIdleTaskNum_--;
            }
            if (taskManager.totalTaskNum_ > 0) {
                taskManager.totalTaskNum_--;
            }
            id = taskManager.taskQueues_[i]->DequeueTaskId();
        }
    }
}

void NativeEngineTest::SetSystemApp(bool flag)
{
    TaskManager::GetInstance().isSystemApp_ = flag;
}

void NativeEngineTest::NotifyShrinkByInBackground(napi_env env)
{
    TaskManager& taskManager = TaskManager::GetInstance();
    taskManager.NotifyShrinkByInBackground(false);

    taskManager.workers_.clear();
    taskManager.NotifyShrinkByInBackground(true);

    Worker* worker1 = reinterpret_cast<Worker*>(WorkerConstructor(env));
    worker1->workerEnv_ = env;
    worker1->hasLongTask_ = true;
    Worker* worker2 = reinterpret_cast<Worker*>(WorkerConstructor(env));
    worker2->workerEnv_ = env;
    worker2->hasLongTask_ = true;

    taskManager.workers_.insert(worker1);
    taskManager.workers_.insert(worker2);
    taskManager.idleWorkers_.clear();
    taskManager.idleWorkers_.insert(worker1);
    taskManager.idleWorkers_.insert(worker2);
    taskManager.NotifyShrinkByInBackground(true);
    taskManager.freeList_.clear();

    taskManager.NotifyShrinkByInBackground(true);
    taskManager.RemoveWorker(worker1);
    taskManager.RemoveWorker(worker2);
}

void NativeEngineTest::EnqueueTask(void* data)
{
    ClearTaskQueue();
    Task* task = static_cast<Task*>(data);
    TaskManager::GetInstance().taskQueues_[task->asyncTaskPriority_]->EnqueueTaskId(task->taskId_);
}

uint32_t NativeEngineTest::NotifyDependencyTaskInfoWithRemainingDependency(napi_env env)
{
    TaskManager& taskManager = TaskManager::GetInstance();
    Task* taskA = new Task();
    taskA->taskId_ = TaskManager::GetInstance().CalculateTaskId(reinterpret_cast<uint64_t>(taskA));
    taskA->env_ = env;
    uint32_t taskBId = taskA->taskId_ + MAX_TIMEOUT_TIME;
    uint32_t taskCId = taskA->taskId_ + MAX_TIMEOUT_TIME + 1;

    std::set<uint32_t> dependSet{taskBId, taskCId};
    taskManager.dependTaskInfos_.emplace(taskA->taskId_, std::move(dependSet));
    std::set<uint32_t> dependentSet{taskA->taskId_};
    taskManager.dependentTaskInfos_.emplace(taskBId, std::move(dependentSet));
    taskManager.EnqueuePendingTaskInfo(taskA->taskId_, Priority::DEFAULT);

    taskManager.NotifyDependencyTaskInfo(taskBId);

    auto taskInfo = taskManager.DequeuePendingTaskInfo(taskA->taskId_);

    taskManager.dependTaskInfos_.erase(taskA->taskId_);
    delete taskA;
    return taskInfo.first;
}

uint32_t NativeEngineTest::NotifyDependencyTaskInfoWithNoDependency(napi_env env)
{
    TaskManager& taskManager = TaskManager::GetInstance();
    ClearTaskQueue();
    Task* taskA = new Task();
    taskA->taskId_ = TaskManager::GetInstance().CalculateTaskId(reinterpret_cast<uint64_t>(taskA));
    taskA->env_ = env;
    uint32_t taskBId = taskA->taskId_ + MAX_TIMEOUT_TIME;

    std::set<uint32_t> dependSet{taskBId};
    taskManager.dependTaskInfos_.emplace(taskA->taskId_, std::move(dependSet));
    std::set<uint32_t> dependentSet{taskA->taskId_};
    taskManager.dependentTaskInfos_.emplace(taskBId, std::move(dependentSet));
    taskManager.EnqueuePendingTaskInfo(taskA->taskId_, Priority::DEFAULT);

    taskManager.NotifyDependencyTaskInfo(taskBId);

    auto taskInfo = taskManager.DequeuePendingTaskInfo(taskA->taskId_);

    taskManager.dependTaskInfos_.erase(taskA->taskId_);
    delete taskA;
    ClearTaskQueue();
    return taskInfo.first;
}

void NativeEngineTest::CleanupTaskManager()
{
    TaskManager& taskManager = TaskManager::GetInstance();
    int maxRetry = 20; // 20 * 50ms = 1s upper bound
    auto retryInterval = std::chrono::milliseconds(50); // 50: 50ms
    bool allWorkersExited = false;
    for (int i = 0; i < maxRetry; i++) {
        size_t workerNum = 0;
        {
            std::lock_guard<std::recursive_mutex> lock(taskManager.workersMutex_);
            workerNum = taskManager.workers_.size();
            if (workerNum == 0) {
                allWorkersExited = true;
                break;
            }
            for (auto* worker : taskManager.workers_) {
                if (worker != nullptr) {
                    worker->PostReleaseSignal();
                }
            }
        }
        std::this_thread::sleep_for(retryInterval);
    }
    if (allWorkersExited) {
        std::this_thread::sleep_for(std::chrono::milliseconds(200)); // 200: 200ms
    }
    if (taskManager.loop_ != nullptr) {
        uv_stop(taskManager.loop_);
    }
    taskManager.balanceTimer_ = nullptr;
    taskManager.expandTimer_ = nullptr;
    taskManager.dispatchHandle_ = nullptr;
    taskManager.loop_ = nullptr;
}

bool NativeEngineTest::ExecuteInThreadRuntimeCreateFail(napi_env env)
{
    Worker* worker = new Worker(env);
    worker->hostEnv_ = nullptr;
    TaskManager& taskManager = TaskManager::GetInstance();
    // Register through NotifyWorkerAdded so the NotifyWorkerExited in the
    // ExecuteInThread early-exit path stays balanced.
    if (!taskManager.NotifyWorkerAdded(worker)) {
        // Refused (e.g. shutdown left over from another test): the early-exit
        // path never runs, so release the worker still owned by this helper and
        // fail the case instead of passing on the empty registry.
        delete worker;
        return false;
    }
    Worker::ExecuteInThread(worker);
    return taskManager.workers_.count(worker) == 0;
}

bool NativeEngineTest::IsShutdownFlagTransition()
{
    TaskManager& taskManager = TaskManager::GetInstance();
    if (taskManager.isShutdown_.load(std::memory_order_acquire)) {
        return false; // the flag must start as false
    }
    if (TaskManager::IsShutdown()) {
        return false;
    }
    taskManager.isShutdown_.store(true, std::memory_order_release);
    bool observedTrue = TaskManager::IsShutdown();
    taskManager.isShutdown_.store(false, std::memory_order_release);
    return observedTrue && !TaskManager::IsShutdown();
}

bool NativeEngineTest::ReleaseWorkerHandlesUnderShutdown(napi_env env)
{
    ExceptionScope scope(env);
    Worker* worker = new Worker(env);
    napi_env workerEnv = nullptr;
    napi_create_runtime(env, &workerEnv);
    worker->workerEnv_ = workerEnv;
    uv_loop_t* loop = worker->GetWorkerLoop();
    ConcurrentHelper::UvHandleInit(loop, worker->performTaskSignal_, NativeEngineTest::foo, worker);
    ConcurrentHelper::UvHandleInit(loop, worker->debuggerOnPostTaskSignal_, NativeEngineTest::foo, worker);
    ConcurrentHelper::UvHandleInit(loop, worker->clearWorkerSignal_, NativeEngineTest::foo, worker);
    TaskManager& taskManager = TaskManager::GetInstance();
    {
        std::lock_guard<std::recursive_mutex> lock(taskManager.workersMutex_);
        taskManager.workers_.insert(worker);
    }
    taskManager.isShutdown_.store(true, std::memory_order_release);
    uv_async_t* req = new uv_async_t;
    req->data = worker;
    Worker::ReleaseWorkerHandles(req);
    // Shutdown branch must skip RemoveWorker: the worker stays in the table, and
    // only the worker-local teardown (CloseHandles / uv_stop) runs.
    bool skippedRemove = false;
    {
        std::lock_guard<std::recursive_mutex> lock(taskManager.workersMutex_);
        skippedRemove = taskManager.workers_.count(worker) == 1;
        taskManager.workers_.erase(worker);
    }
    taskManager.isShutdown_.store(false, std::memory_order_release);
    // CloseHandles posted uv close callbacks: drain them on the worker loop (the
    // first run only clears the stop flag left by uv_stop), then destroy the runtime
    // this test created: the Worker destructor does not own workerEnv_.
    uv_run(loop, UV_RUN_NOWAIT);
    uv_run(loop, UV_RUN_NOWAIT);
    napi_destroy_runtime(worker->workerEnv_);
    worker->workerEnv_ = nullptr;
    delete req;
    delete worker;
    // Observe the pending exception before the local ExceptionScope clears it.
    bool pending = true;
    if (napi_is_exception_pending(env, &pending) != napi_ok) {
        pending = true;
    }
    return skippedRemove && !pending;
}

bool NativeEngineTest::ExecuteInThreadEarlyExitUnderShutdown(napi_env env)
{
    ExceptionScope scope(env);
    Worker* worker = new Worker(env);
    worker->hostEnv_ = nullptr; // napi_create_runtime fails -> ExecuteInThread early-exit branch
    TaskManager& taskManager = TaskManager::GetInstance();
    // Register through NotifyWorkerAdded so the NotifyWorkerExited in the
    // ExecuteInThread early-exit path stays balanced.
    if (!taskManager.NotifyWorkerAdded(worker)) {
        return false;
    }
    uint32_t expandingBefore = taskManager.expandingCount_.load();
    taskManager.isShutdown_.store(true, std::memory_order_release);
    Worker::ExecuteInThread(worker); // synchronous: early-exit deletes the worker itself
    // Even under shutdown the early-exit must deregister itself: a pointer the
    // thread is about to delete must never stay in workers_ for the manager
    // destructor to iterate. NotifyWorkerCreateFailed stays shutdown-guarded.
    bool deregistered = taskManager.workers_.count(worker) == 0;
    taskManager.isShutdown_.store(false, std::memory_order_release);
    bool expandingUnchanged = taskManager.expandingCount_.load() == expandingBefore;
    // Observe the pending exception before the local ExceptionScope clears it.
    bool pending = true;
    if (napi_is_exception_pending(env, &pending) != napi_ok) {
        pending = true;
    }
    return deregistered && expandingUnchanged && !pending;
}

bool NativeEngineTest::StopTaskManagerLoop()
{
    TaskManager& taskManager = TaskManager::GetInstance();
    int maxRetry = 100; // 100 * 50ms = 5s upper bound
    auto retryInterval = std::chrono::milliseconds(50); // 50: 50ms
    for (int i = 0; i < maxRetry; i++) {
        if (taskManager.loop_ != nullptr) {
            break;
        }
        std::this_thread::sleep_for(retryInterval);
    }
    if (taskManager.loop_ == nullptr) {
        return false;
    }
    uv_stop(taskManager.loop_);
    uv_async_send(taskManager.dispatchHandle_);
    for (int i = 0; i < maxRetry; i++) {
        if (taskManager.loop_ == nullptr) {
            // The manager thread deleted the loop: forget its handles, otherwise a
            // later TryTriggerExpand would uv_async_send a handle on the dead loop.
            taskManager.isHandleInited_ = false;
            taskManager.dispatchHandle_ = nullptr;
            taskManager.stopHandle_ = nullptr;
            taskManager.balanceTimer_ = nullptr;
            taskManager.expandTimer_ = nullptr;
            return true;
        }
        std::this_thread::sleep_for(retryInterval);
    }
    return false;
}

static Task* CreateStateTask(napi_env env, TaskType type, ExecuteState state)
{
    napi_value thisValue = NapiHelper::CreateObject(env);
    napi_value func = nullptr;
    napi_create_string_utf8(env, "testFunc", NAPI_AUTO_LENGTH, &func);
    napi_value taskName = NapiHelper::CreateEmptyString(env);
    napi_value args[1] = {nullptr};
    Task* task = Task::GenerateTask(env, thisValue, func, taskName, args, 0);
    if (task == nullptr) {
        return nullptr;
    }
    task->UpdateTaskType(type);
    task->taskState_ = state;
    TaskManager::GetInstance().RemoveTask(task->taskId_);
    napi_wrap(env, thisValue, task, [](napi_env environment, void* data, void* hint) {
        delete reinterpret_cast<Task*>(data);
    }, nullptr, nullptr);
    return task;
}

static napi_value SerializeNoopCb(napi_env env, napi_callback_info info)
{
    napi_value undefined = nullptr;
    napi_get_undefined(env, &undefined);
    return undefined;
}

bool NativeEngineTest::AsyncExecuteTaskImmediatelyCanceledSkips(napi_env env)
{
    ExceptionScope scope(env);
    AsyncRunner runner;
    runner.runningCapacity_ = 1;
    Task* task = CreateStateTask(env, TaskType::TASK, ExecuteState::CANCELED);
    if (task == nullptr) {
        return false;
    }
    task->SetValid(false); // the reject timer path stays a no-op for the stack runner
    AsyncRunner::ExecuteTaskImmediately(&runner, task); // !enqueued -> reject + trigger
    return task->taskState_ == ExecuteState::CANCELED; // never enqueued
}

bool NativeEngineTest::AsyncTriggerWaitingTaskSkipsCanceled(napi_env env)
{
    ExceptionScope scope(env);
    AsyncRunner runner;
    runner.runningCapacity_ = 1;
    runner.runningCount_ = 1;
    Task* task = CreateStateTask(env, TaskType::TASK, ExecuteState::CANCELED);
    if (task == nullptr) {
        return false;
    }
    task->SetValid(false); // the post-loop reject stays a no-op for the stack runner
    runner.tasks_.push_back(task);
    runner.TriggerWaitingTask(); // pops, skips the canceled task, rejects afterwards
    return runner.tasks_.empty() && task->taskState_ == ExecuteState::CANCELED;
}

bool NativeEngineTest::SeqRunnerTriggerTaskDispatchesFront(napi_env env)
{
    ExceptionScope scope(env);
    SequenceRunner seqRunner;
    uint64_t seqId = 9850; // 9850: unique test runner id
    SequenceRunnerManager::GetInstance().StoreRunner(seqId, &seqRunner);
    Task* task = CreateStateTask(env, TaskType::TASK, ExecuteState::NOT_FOUND);
    if (task == nullptr) {
        RemoveRunner(seqId);
        return false;
    }
    seqRunner.tasks_.push_back(task);
    seqRunner.TriggerTask(env); // dispatches the front task into the manager queue
    bool dispatched = seqRunner.currentTaskId_.load() == task->taskId_ &&
        task->taskState_ == ExecuteState::WAITING;
    TaskManager::GetInstance().RemoveTask(task->taskId_);
    RemoveRunner(seqId);
    return dispatched;
}

bool NativeEngineTest::GetSerializeResultReleasesFuncOnArgsFail(napi_env env)
{
    ExceptionScope scope(env);
    napi_value func = nullptr;
    napi_create_function(env, "serializeFailArgs", NAPI_AUTO_LENGTH, SerializeNoopCb, nullptr, &func);
    napi_value external = nullptr;
    napi_create_external(env, nullptr, nullptr, nullptr, &external);
    std::tuple<napi_value, napi_value, bool, bool> params = {nullptr, nullptr, false, false};
    auto [serFunction, serArguments] = Task::GetSerializeResult(env, func, external, params);
    napi_value exception = nullptr;
    napi_get_and_clear_last_exception(env, &exception);
    // The function data must be released before the failure return (task.cpp leak fix).
    return serFunction == nullptr && serArguments == nullptr && exception != nullptr;
}

bool NativeEngineTest::TaskManagerDestructorTeardownBranches()
{
    bool wasShutdown = TaskManager::IsShutdown();
    // A never-started manager: the destructor tears the null loop state down from
    // the current thread (TimerStop/UvHandleClose null branches).
    TaskManager* fresh = new TaskManager();
    delete fresh;
    // A joinable manager thread: the destructor joins it before the teardown.
    TaskManager* joined = new TaskManager();
    joined->workerManagerThread_ = std::thread([]() {});
    delete joined;
    TaskManager::GetInstance().isShutdown_.store(wasShutdown, std::memory_order_release);
    // The local destructors must leave the singleton gate as this case found it.
    return TaskManager::IsShutdown() == wasShutdown;
}

bool NativeEngineTest::TryTriggerExpandStoppingAndStopLoopBody()
{
    TaskManager& taskManager = TaskManager::GetInstance();
    taskManager.isStopping_.store(true, std::memory_order_release);
    taskManager.TryTriggerExpand(); // stopping refuses the expand early
    taskManager.isStopping_.store(false, std::memory_order_release);
    // The stop callback body runs on the singleton with its current state.
    TaskManager::StopTaskManagerLoop(nullptr);
    return !taskManager.isHandleInited_.load();
}

bool NativeEngineTest::TaskManagerDestructorSignalsWorkers(napi_env env)
{
    Worker* worker = new Worker(env);
    TaskManager* manager = new TaskManager();
    {
        std::lock_guard<std::recursive_mutex> lock(manager->workersMutex_);
        manager->workers_.insert(worker);
        manager->workers_.insert(nullptr);
    }
    delete manager;
    TaskManager::GetInstance().isShutdown_.store(false, std::memory_order_release);
    delete worker;
    return !TaskManager::IsShutdown();
}

bool NativeEngineTest::ReleaseWorkerHandlesNotFreeSkipsRemove(napi_env env)
{
    ExceptionScope scope(env);
    ClearTaskQueue();
    Worker* worker = new Worker(env);
    napi_env workerEnv = nullptr;
    napi_create_runtime(env, &workerEnv);
    worker->workerEnv_ = workerEnv;
    worker->runningCount_ = 1;
    TaskManager& taskManager = TaskManager::GetInstance();
    taskManager.suspend_ = false;
    {
        std::lock_guard<std::recursive_mutex> lock(taskManager.workersMutex_);
        taskManager.workers_.insert(worker);
    }
    uv_async_t* req = new uv_async_t;
    req->data = worker;
    Worker::ReleaseWorkerHandles(req);
    bool skippedRemove = false;
    {
        std::lock_guard<std::recursive_mutex> lock(taskManager.workersMutex_);
        skippedRemove = taskManager.workers_.count(worker) == 1;
        taskManager.workers_.erase(worker);
        taskManager.idleWorkers_.erase(worker);
        taskManager.timeoutWorkers_.erase(worker);
    }
    delete req;
    // Destroy the runtime this test created: the Worker destructor does not own
    // workerEnv_ (no handles were initialized, so there is nothing to drain).
    napi_destroy_runtime(worker->workerEnv_);
    worker->workerEnv_ = nullptr;
    delete worker;
    return skippedRemove;
}

bool NativeEngineTest::ExecuteInThreadPrepareFailNotifiesCreateFailed(napi_env env)
{
    ExceptionScope scope(env);
    auto hostEngine = reinterpret_cast<NativeEngine*>(env);
    hostEngine->SetInitWorkerFunc(nullptr);
    Worker* worker = new Worker(env);
    TaskManager& taskManager = TaskManager::GetInstance();
    // Register through NotifyWorkerAdded so the NotifyWorkerExited in the
    // ExecuteInThread tail stays balanced.
    if (!taskManager.NotifyWorkerAdded(worker)) {
        // Refused (e.g. shutdown left over from another test): restore this
        // helper's own engine setting, release the worker that was never
        // handed to the thread, and fail without the completion path.
        hostEngine->SetInitWorkerFunc([](NativeEngine* engine) {}); // LOCV_EXCL_BR_LINE
        delete worker;
        return false;
    }
    uint32_t expandingBefore = taskManager.expandingCount_.load();
    Worker::ExecuteInThread(worker);
    bool removed = false;
    {
        std::lock_guard<std::recursive_mutex> lock(taskManager.workersMutex_);
        removed = taskManager.workers_.count(worker) == 0;
        taskManager.idleWorkers_.erase(worker);
        taskManager.timeoutWorkers_.erase(worker);
    }
    hostEngine->SetInitWorkerFunc([](NativeEngine* engine) {}); // LOCV_EXCL_BR_LINE
    return removed && (expandingBefore - taskManager.expandingCount_.load() == 1);
}

bool NativeEngineTest::NotifyWorkerAddedRefusedAfterShutdown(napi_env env)
{
    TaskManager& taskManager = TaskManager::GetInstance();
    uint32_t liveBefore = taskManager.liveWorkers_;
    Worker* worker = new Worker(env);
    taskManager.isShutdown_.store(true, std::memory_order_release);
    bool accepted = taskManager.NotifyWorkerAdded(worker);
    taskManager.isShutdown_.store(false, std::memory_order_release);
    // After shutdown the admission must refuse without counting or registering.
    bool refused = !accepted && taskManager.workers_.count(worker) == 0 &&
        taskManager.liveWorkers_ == liveBefore;
    delete worker;
    return refused;
}

bool NativeEngineTest::EarlyReleaseRequestSkipsRunLoop(napi_env env)
{
    ExceptionScope scope(env);
    TaskManager& taskManager = TaskManager::GetInstance();
    uint32_t liveBefore = taskManager.liveWorkers_;
    Worker* worker = new Worker(env);
    if (!taskManager.NotifyWorkerAdded(worker)) {
        delete worker;
        return false;
    }
    // Release request while the handle is not initialized yet: must be kept
    // pending instead of dropped.
    worker->PostReleaseSignal();
    bool requested = worker->releaseRequested_.load(std::memory_order_acquire);
    // Consumes the request before RunLoop, exits, deregisters and self-releases.
    Worker::ExecuteInThread(worker);
    bool removed = taskManager.workers_.count(worker) == 0;
    bool balanced = taskManager.liveWorkers_ == liveBefore;
    // Observe the pending exception before the local ExceptionScope clears it.
    bool pending = true;
    if (napi_is_exception_pending(env, &pending) != napi_ok) {
        pending = true;
    }
    return requested && removed && balanced && !pending;
}

bool NativeEngineTest::EarlyReleaseSignalOrdersHandoff(napi_env env)
{
    ExceptionScope scope(env);
    Worker* worker = new Worker(env);
    napi_env workerEnv = nullptr;
    napi_create_runtime(env, &workerEnv);
    worker->workerEnv_ = workerEnv;
    uv_loop_t* loop = worker->GetWorkerLoop();
    ConcurrentHelper::UvHandleInit(loop, worker->clearWorkerSignal_, NativeEngineTest::foo, worker);
    // Worker side finished the handle init and published readiness.
    worker->handleReady_.store(true, std::memory_order_release);
    // Manager scan at this moment (after init, before the worker consumed the
    // request): even with a ready handle the request must still be recorded, the
    // store precedes the readiness check in PostReleaseSignal.
    worker->PostReleaseSignal();
    bool requestKeptWhenReady = worker->releaseRequested_.load(std::memory_order_acquire);
    // Handle not ready yet: the request is kept pending, nothing is sent.
    worker->releaseRequested_.store(false, std::memory_order_release);
    worker->handleReady_.store(false, std::memory_order_release);
    worker->PostReleaseSignal();
    bool requestKeptWhenPending = worker->releaseRequested_.load(std::memory_order_acquire);
    ConcurrentHelper::UvHandleClose(worker->clearWorkerSignal_);
    uv_run(loop, UV_RUN_NOWAIT);
    uv_run(loop, UV_RUN_NOWAIT);
    napi_destroy_runtime(worker->workerEnv_);
    worker->workerEnv_ = nullptr;
    delete worker;
    bool pending = true;
    if (napi_is_exception_pending(env, &pending) != napi_ok) {
        pending = true;
    }
    return requestKeptWhenReady && requestKeptWhenPending && !pending;
}

static std::atomic<uint32_t> g_handshakeDeliveryCount = 0;
static void CountingSignalCb(const uv_async_t* req)
{
    (void)req;
    g_handshakeDeliveryCount.fetch_add(1, std::memory_order_relaxed);
}

bool NativeEngineTest::ConcurrentReleaseHandshakeTerminates(napi_env env)
{
    ExceptionScope scope(env);
    Worker* worker = new Worker(env);
    napi_env workerEnv = nullptr;
    napi_create_runtime(env, &workerEnv);
    worker->workerEnv_ = workerEnv;
    uv_loop_t* loop = worker->GetWorkerLoop();
    ConcurrentHelper::UvHandleInit(loop, worker->clearWorkerSignal_, CountingSignalCb, worker);
    auto closeAndFree = [worker, workerEnv, loop]() { // lambda keeps friend access
        ConcurrentHelper::UvHandleClose(worker->clearWorkerSignal_);
        uv_run(loop, UV_RUN_NOWAIT);
        uv_run(loop, UV_RUN_NOWAIT);
        napi_destroy_runtime(workerEnv);
        worker->workerEnv_ = nullptr;
        delete worker;
    };
    uint32_t iterations = 100; // 100: bounded concurrent rounds
    for (uint32_t i = 0; i < iterations; i++) {
        worker->releaseRequested_.store(false, std::memory_order_relaxed);
        worker->handleReady_.store(false, std::memory_order_relaxed);
        uint32_t deliveredBefore = g_handshakeDeliveryCount.load(std::memory_order_relaxed);
        bool sawRequest = false;
        std::thread sender([&worker]() { worker->PostReleaseSignal(); });
        std::thread starter([&worker, &sawRequest]() {
            // The concurrent early-exit decision of the worker side.
            sawRequest = worker->PublishReadyAndCheckRequest();
        });
        sender.join();
        starter.join();
        uv_run(loop, UV_RUN_NOWAIT); // deliver a pending send, if any
        bool delivered = g_handshakeDeliveryCount.load(std::memory_order_relaxed) > deliveredBefore;
        if (!sawRequest && !delivered) {
            closeAndFree();
            return false; // both sides read stale values: handoff lost
        }
    }
    closeAndFree();
    return true;
}

bool NativeEngineTest::ConcurrentCloseAndSignalIsSerialized(napi_env env)
{
    ExceptionScope scope(env);
    Worker* worker = new Worker(env);
    napi_env workerEnv = nullptr;
    napi_create_runtime(env, &workerEnv);
    worker->workerEnv_ = workerEnv;
    uv_loop_t* loop = worker->GetWorkerLoop();
    ConcurrentHelper::UvHandleInit(loop, worker->clearWorkerSignal_, CountingSignalCb, worker);
    // Publish readiness so the sender's branch is live: without it PostReleaseSignal
    // short-circuits on handleReady_ and never checks the handle.
    worker->handleReady_.store(true, std::memory_order_relaxed);
    uint32_t sent = g_handshakeDeliveryCount.load(std::memory_order_relaxed);
    worker->PostReleaseSignal(); // order A: a live ready handle must be sent to
    uv_run(loop, UV_RUN_NOWAIT);
    uint32_t closed = g_handshakeDeliveryCount.load(std::memory_order_relaxed);
    worker->CloseHandles();
    worker->PostReleaseSignal(); // order B: a closed handle must be skipped
    uv_run(loop, UV_RUN_NOWAIT);
    bool bothOrders = closed > sent && g_handshakeDeliveryCount.load(std::memory_order_relaxed) == closed;
    uint32_t iterations = 100; // 100: bounded concurrent rounds
    std::thread sender([&worker, iterations]() {
        for (uint32_t i = 0; i < iterations; i++) {
            worker->PostReleaseSignal(); // readiness stays published: the send is live
        }
    });
    std::thread closer([&worker, &loop, iterations]() {
        for (uint32_t i = 0; i < iterations; i++) {
            // Re-init writes the raw pointer before uv_async_init: keep it in the lock.
            {
                std::lock_guard<std::mutex> lock(worker->releaseSignalMutex_);
                ConcurrentHelper::UvHandleInit(loop, worker->clearWorkerSignal_, CountingSignalCb, worker);
            }
            worker->CloseHandles(); // concurrent close vs the sender's send
        }
    });
    sender.join();
    closer.join();
    for (int i = 0; i < 5; i++) { // 5: drain the accumulated close callbacks
        uv_run(loop, UV_RUN_NOWAIT);
    }
    napi_destroy_runtime(worker->workerEnv_);
    worker->workerEnv_ = nullptr;
    delete worker;
    bool pending = true;
    if (napi_is_exception_pending(env, &pending) != napi_ok) {
        pending = true;
    }
    return bothOrders && !pending;
}
} // namespace Commonlibrary::Concurrent::TaskPoolModule
