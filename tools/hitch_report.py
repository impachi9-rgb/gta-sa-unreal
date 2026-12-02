"""Ranks the causes of long frames from -SaHitchLog's stack samples (Saved/Perf/<name>-hitchstacks.json,
SaHitchStacks.cpp; docs/notes/hitch-detector.ru.md).

Each hitch carries samples of the game, render and RHI threads taken every millisecond once the frame ran
past the sampler's start time. For each sampling moment the script follows the chain of waits: the game
thread busy is the cause; the game thread waiting (frame sync, a fence, an event) passes it to the render
thread; a waiting render thread passes it to the RHI threads; RHI threads waiting on the GPU or in Present
make it "GPU / present". The busy stack gets a cause category (PSO compile, shader creation, GC, async
loading, texture streaming, component registration, memory, the port's own code ...) and a signature: the
innermost named function outside the allocator and the OS, plus the innermost function of the port
(Sa*, FSa*, sa::) the call came from. A hitch's cause is the signature of most of its moments.

    python tools/hitch_report.py build/perf-routes/hitch/hitch-flight-1-hitchstacks.json
    python tools/hitch_report.py <file or folder> ... [--top 20] [--stacks 3] [--markdown out.md] [--json out.json]

The table: signature, hitches it held, sampled ms in all hitches, total and worst frame ms of the hitches
it held. --stacks N prints the N most sampled stacks of each of the top signatures.
"""
import argparse
import glob
import json
import os
import re
import sys
from collections import Counter, defaultdict

# Frames of the OS, the C runtime and the allocator: skipped when naming what a busy stack does.
NOISE = re.compile(
    r'^(Nt|Zw|Rtl|Ldr|Ki)[A-Z]|^(memcpy|memset|memmove|memcmp|strlen|wcslen|_?malloc|_?free|realloc|operator new|operator delete)'
    r'|^FMemory::|^FMalloc|^FPlatformMemory|^FWindowsPlatformMemory|^mi_|^_mi_|^tbb|^rml::|^FGenericPlatformMemory'
    r'|^TArray<|^TSparseArray<|^TSet<|^TMap<|^TBitArray<|^FString::|^TStringBuilder|^FName::|^FCrc::'
    r'|^std::|^__|^invoke_main|^BaseThreadInitThunk|^RtlUserThreadStart|^FRunnableThreadWin::'
)
NOISE_MODULES = {'ntdll.dll', 'kernel32.dll', 'kernelbase.dll', 'ucrtbase.dll', 'vcruntime140.dll', 'vcruntime140_1.dll',
                 'msvcp140.dll', 'win32u.dll', 'user32.dll', 'tbbmalloc.dll'}

# A thread whose stack (from the leaf) reaches one of these before any real work is waiting.
WAIT = re.compile(
    r'WaitForSingleObject|WaitForMultipleObjects|SleepConditionVariable|WaitOnAddress|NtWaitFor|NtDelayExecution|ZwWaitFor'
    r'|NtAlertThreadByThreadId|NtSignalAndWait|NtYieldExecution|SwitchToThread|NtWaitForAlertByThreadId|SleepEx|^Sleep$|NtRemoveIoCompletion|GetQueuedCompletionStatus'
    r'|FEvent.*::Wait|FWindowsEvent::Wait|FEventWin::Wait|FPlatformProcess::Sleep|FWindowsPlatformProcess::Sleep'
    r'|ParkingLot::|FSemaphore.*Wait|FWaitEvent|::WaitUntilTasksComplete|TaskGraph.*Wait|FTaskGraphCompatibility|WaitForTask'
    r'|ProcessThreadUntilRequestReturn|ProcessThreadUntilIdle|FRenderCommandFence::Wait|FFrameEndSync::Sync'
    r'|WaitForOutstandingTasksOnly|FRHICommandListExecutor::Wait|WaitForRHIThreadTasks|BlockUntilGPUIdle|FlushRenderingCommands'
    r'|FTaskEvent::Wait|UE::Tasks::Wait|ManualResetEvent::Wait|AutoResetEvent::Wait|FTaskBase::Wait|UE::Tasks::Private::.*Wait|FDynamicRHI::RHIBlock|RHIThreadFence')
# A wait that is the GPU's (or the swap chain's), not another CPU thread's.
GPU_WAIT = re.compile(r'Present|WaitForFence|ID3D12Fence|D3D12Fence|FD3D12SyncPoint|BlockUntilGPUIdle|D3D12Queue|DXGI'
                      r'|FD3D12DynamicRHI::ProcessInterruptQueue|WaitForGPU|nvwgf|amdxc|igd', re.I)

CATEGORIES = [
    ('PSO compile', re.compile(r'PipelineState|PSOPrecache|CreateGraphicsPipeline|CreateComputePipeline|CreatePipelineLibrary'
                               r'|LoadGraphicsPipeline|D3D12PipelineState|CompileGraphicsPipeline|PipelineFileCache|ShaderPipelineCache')),
    ('shader creation', re.compile(r'RHICreate\w*Shader|CreateShader|FShaderMapResource|ShaderCodeLibrary|FShaderCodeArchive'
                                   r'|FShaderMap\w*::|LoadShader|D3DCompile|dxcompiler|dxil')),
    ('GC', re.compile(r'CollectGarbage|GarbageCollect|IncrementalPurge|FRealtimeGC|IncrementalDestroy|ConditionalBeginDestroy'
                      r'|FlushAsyncPurge|ClearUnreachable|DeleteObjects|UObject::BeginDestroy')),
    ('async loading', re.compile(r'FlushAsyncLoading|AsyncLoading|LoadPackage|FAsyncPackage|ProcessAsyncLoading|FLinkerLoad'
                                 r'|ZenLoader|IoDispatcher|PostLoad')),
    ('texture streaming', re.compile(r'RenderAssetStreaming|TextureStreaming|FStreamingManager|UpdateResourceStreaming'
                                     r'|FTexture2DMip|TextureMipDataProvider|StreamingRenderAsset')),
    ('component registration', re.compile(r'RegisterComponent|CreateRenderState|SendRenderTransform|AddPrimitive|AddToScene'
                                          r'|UpdateAllPrimitiveSceneInfos|FPrimitiveSceneInfo::|CreatePhysicsState|RecreateRenderState'
                                          r'|DestroyRenderState|UnregisterComponent|MarkRenderStateDirty|UpdateComponentToWorld')),
    ('memory', re.compile(r'FMemory::Trim|FMalloc\w*::Trim|VirtualAlloc|VirtualFree|MapViewOfFile|FMallocBinned\w*::Trim|HeapAlloc|RtlpHeap|MmAccessFault')),
    ('GPU resource creation', re.compile(r'RHICreate\w*(Texture|Buffer)|CreateCommittedResource|CreatePlacedResource|D3D12.*Allocator'
                                         r'|FD3D12Texture|FD3D12Buffer|RHIUpdateTexture|RHILockBuffer|UploadHeap')),
]
PORT = re.compile(r'^(F|U|A|E|I)?Sa[A-Z]\w*(::|$)|^sa::|^Sa[A-Z]\w*::|^\w+::Sa[A-Z]|^`anonymous namespace\'::Sa[A-Z]')


def is_noise(frame):
    if not frame['fn']:
        return True
    if frame.get('module', '').lower() in NOISE_MODULES:
        return True
    return bool(NOISE.search(frame['fn']))


def short(fn):
    """A function name without its argument list and template noise."""
    fn = re.sub(r'\(.*\)\s*(const)?$', '', fn)
    fn = re.sub(r'`anonymous namespace\'::', '', fn)
    while True:
        inner = re.sub(r'<[^<>]*>', '', fn)
        if inner == fn:
            return fn
        fn = inner


def frame_name(frame):
    return short(frame['fn']) if frame['fn'] else '%s+%s' % (frame.get('module', '?'), frame.get('offset', '?'))


def is_unnamed_syscall(leaf, caller):
    """Runs before ADR 0167 named no OS frame ("ntdll.dll+0x0"): a leaf in ntdll called from KERNELBASE is a
    system call stub reached through a KERNELBASE wait (WaitForSingleObjectEx and the like); the heap, the other
    busy ntdll path, is called from the C runtime or the allocator instead."""
    return (not leaf['fn'] and not caller['fn'] and leaf.get('module', '').lower() == 'ntdll.dll'
            and caller.get('module', '').lower() == 'kernelbase.dll')


def is_waiting(stack, frames):
    """The stack, leaf first, starts in a wait: the OS and the allocator first, then a wait primitive before the
    first frame of real work."""
    if len(stack) >= 2 and is_unnamed_syscall(frames[stack[0]], frames[stack[1]]):
        return True
    for index in stack[:12]:
        fn = frames[index]['fn']
        if fn and WAIT.search(fn):
            return True
        if not is_noise(frames[index]):
            # The first real frame decides; a wait wrapper of the engine is still matched above.
            return False
    return False


def categorize(stack, frames):
    names = [frames[i]['fn'] for i in stack if frames[i]['fn']]
    for category, pattern in CATEGORIES:
        if any(pattern.search(n) for n in names):
            return category
    return None


def signature(thread, stack, frames, gpu_wait=False):
    """'<category>: <innermost real function> < <innermost port function>' of a busy (or GPU-waiting) stack."""
    if gpu_wait:
        leaf = next((frames[i] for i in stack if frames[i]['fn'] and GPU_WAIT.search(frames[i]['fn'])), None)
    else:
        leaf = next((frames[i] for i in stack if not is_noise(frames[i])), None)
    port = next((frames[i] for i in stack if frames[i]['fn'] and PORT.search(short(frames[i]['fn']))), None)
    if gpu_wait:
        category = 'GPU / present'
    else:
        category = categorize(stack, frames) or ('port code' if port else 'engine')
    text = '%s: %s' % (category, frame_name(leaf) if leaf else (frame_name(frames[stack[0]]) if stack else '?'))
    if port and port is not leaf:
        text += ' < ' + frame_name(port)
    return '[%s] %s' % (thread, text)


# What a waiting thread waits for: the next thread of the frame, or nothing (an idle task loop).
WAITS_ON_RENDER = re.compile(r'FRenderCommandFence::Wait|FFrameEndSync::Sync|FlushRenderingCommands')
WAITS_ON_RHI = re.compile(r'FRHICommandListImmediate::Wait|FRHICommandListExecutor::Wait|WaitForRHIThreadTasks|RHIThreadFence|WaitForDispatch'
                          r'|FRHICommandListImmediate::ImmediateFlush|FRHICommandListExecutor::Submit|BlockUntilGPUIdle')
TASK_PUMP = re.compile(r'ProcessTasks|FTaskThreadBase::|ParkingLot::|UE::Tasks::|WaitOnNamed|WaitUntilTask|FTaskGraphCompatibility|::Wait|WaitForTask|TryExecuteTask'
                       r'|TGraphTask<|FEventWin|FWindowsEvent')
THREAD_MAIN = re.compile(r'RenderingThreadMain|FRenderingThread::Run|FRHIThread::Run|FD3D12Thread::Run|FRunnableThreadWin'
                         r'|GuardedMain|FEngineLoop::Tick$')


def waited_in(stack, frames):
    """The first frame of a waiting stack that is neither the OS, a wait primitive nor the task graph's pump:
    the work that waits. None when the thread is idle in its own loop."""
    for index in stack:
        frame = frames[index]
        if is_noise(frame) or WAIT.search(frame['fn']) or TASK_PUMP.search(frame['fn']):
            continue
        return None if THREAD_MAIN.search(short(frame['fn'])) else frame
    return None


def waiting_chain(threads, stacks, frames, order):
    """Every sampled thread waits. Follows game -> render -> rhi while each waits on the next; the last thread
    that waits on something else (worker tasks, the loader) names the moment: '[render] waiting on tasks:
    FVisibilityTaskData::ProcessRenderThreadTasks'. Worker threads are not sampled, so their work is not named."""
    last = None
    for thread in order:
        if thread not in threads:
            continue
        stack = stacks[threads[thread][0]]
        names = [frames[i]['fn'] for i in stack if frames[i]['fn']]
        if thread == 'game' and any(WAITS_ON_RENDER.search(n) for n in names):
            last = last or ('game', 'render thread')
            continue
        if thread == 'render' and any(WAITS_ON_RHI.search(n) for n in names):
            last = ('render', 'RHI thread')
            continue
        work = waited_in(stack, frames)
        if work is not None:
            return '[%s] waiting on tasks: %s' % (thread, frame_name(work))
        if thread == 'game':
            return '[game] waiting: unknown'
    if last:
        return '[%s] waiting on the %s (idle at the sample)' % last
    return 'unknown'


def moment_causes(hitch, data):
    """The samples of one hitch grouped by moment; for each moment the thread that held it and its signature."""
    frames, stacks = data['frames'], data['stacks']
    moments = defaultdict(dict)
    for thread, at_ms, stack, scope, pso in hitch['samples']:
        moments[at_ms][thread] = (stack, scope, pso)
    order = list(data['threads'])
    causes = []
    for at_ms in sorted(moments):
        threads = moments[at_ms]
        held = None
        for thread in order:
            if thread not in threads:
                continue
            stack = stacks[threads[thread][0]]
            if not is_waiting(stack, frames):
                held = signature(thread, stack, frames)
                break
        if held is None:
            # Every thread waits: on the GPU when an RHI thread waits on a fence or in Present, else on the
            # game thread's wait (another worker, the loader, the task graph).
            for thread in reversed(order):
                if thread in threads and thread.startswith('rhi'):
                    stack = stacks[threads[thread][0]]
                    if any(frames[i]['fn'] and GPU_WAIT.search(frames[i]['fn']) for i in stack[:24]):
                        held = signature(thread, stack, frames, gpu_wait=True)
                        break
            if held is None:
                held = waiting_chain(threads, stacks, frames, order)
            held = held or 'unknown'
        scope = threads.get('game', (None, '', 0))[1]
        causes.append((at_ms, held, scope))
    return causes


def load(paths):
    files = []
    for path in paths:
        if os.path.isdir(path):
            files += sorted(glob.glob(os.path.join(path, '*-hitchstacks.json')))
        else:
            files += sorted(glob.glob(path))
    if not files:
        sys.exit('no *-hitchstacks.json in ' + ', '.join(paths))
    runs = []
    for path in files:
        with open(path, encoding='utf-8') as handle:
            runs.append((os.path.basename(path)[:-len('-hitchstacks.json')], json.load(handle)))
    return runs


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('paths', nargs='+', help='-hitchstacks.json files or folders with them')
    parser.add_argument('--top', type=int, default=20, help='rows of the cause table (20)')
    parser.add_argument('--stacks', type=int, default=0, help='print the N most sampled stacks of each top signature')
    parser.add_argument('--hitches', type=int, default=10, help='list the N longest hitches with their causes (10)')
    parser.add_argument('--markdown', help='also write the report to this file')
    parser.add_argument('--json', help='write the ranked causes as JSON')
    options = parser.parse_args()

    runs = load(options.paths)
    table = defaultdict(lambda: {'hitches': 0, 'samples': 0, 'sampled_ms': 0.0, 'total_ms': 0.0, 'worst_ms': 0.0, 'stacks': Counter(),
                                 'pso': 0})
    longest = []
    lines = []
    total_hitches = 0
    for name, data in runs:
        sampler = data['sampler']
        every = data['every_ms']
        lines.append('%s: %d hitches; sampled from %.1f ms every %.1f ms (threads %s); %d captures, %d failed, %.1f us mean, %.1f us max'
                     % (name, len(data['hitches']), data['from_ms'], every, ', '.join(data['threads']), sampler['captures'],
                        sampler['failed'], sampler['capture_mean_us'], sampler['capture_max_us']))
        named = sum(1 for f in data['frames'] if f['fn'])
        if data['frames'] and named < len(data['frames']) // 2:
            lines.append('  only %d of %d frames have names: is the .pdb beside the executable?' % (named, len(data['frames'])))
        for hitch in data['hitches']:
            total_hitches += 1
            causes = moment_causes(hitch, data)
            counts = Counter(c[1] for c in causes)
            for at_ms, held, scope in causes:
                row = table[held]
                row['samples'] += 1
                row['sampled_ms'] += every
            if counts:
                main_cause = counts.most_common(1)[0][0]
            else:
                main_cause = 'not sampled (frame shorter than the start time on the sampler\'s clock)'
            row = table[main_cause]
            row['hitches'] += 1
            row['total_ms'] += hitch['frame_ms']
            row['worst_ms'] = max(row['worst_ms'], hitch['frame_ms'])
            row['pso'] += hitch.get('pso_precompiles', 0) > 0
            # The stacks behind the signature, for --stacks.
            by_moment = defaultdict(dict)
            for thread, at_ms, stack, scope, pso in hitch['samples']:
                by_moment[at_ms][thread] = stack
            for at_ms, held, scope in causes:
                thread = held[1:held.index(']')] if held.startswith('[') else 'game'
                stack = by_moment[at_ms].get(thread)
                if stack is not None:
                    table[held]['stacks'][(name, stack)] += 1
            longest.append((hitch['frame_ms'], name, hitch, counts))

    ranked = sorted(table.items(), key=lambda kv: (-kv[1]['total_ms'], -kv[1]['sampled_ms']))
    lines += ['', '%d hitches. Causes, by the frame ms of the hitches they held:' % total_hitches, '',
              '| cause (thread: category: function < port function) | hitches | total ms | worst ms | sampled ms | with PSO precompiles |',
              '|---|---|---|---|---|---|']
    for key, row in ranked[:options.top]:
        lines.append('| %s | %d | %.1f | %.1f | %.0f | %d |' % (key.replace('|', '/'), row['hitches'], row['total_ms'], row['worst_ms'],
                                                         row['sampled_ms'], row['pso']))
    if options.hitches:
        lines += ['', 'Longest hitches:', '']
        for frame_ms, name, hitch, counts in sorted(longest, key=lambda x: -x[0])[:options.hitches]:
            parts = ', '.join('%s x%d' % (k, v) for k, v in counts.most_common(3)) or 'not sampled'
            lines.append('- %s at %.2f s: %.1f ms (game %.1f, render %.1f, GPU %.1f; gc %d, async %d, PSO precompiles %d; systems %s): %s'
                         % (name, hitch['time_s'], frame_ms, hitch['game_thread_ms'], hitch['render_thread_ms'], hitch['gpu_ms'],
                            hitch['gc'], hitch['async_packages'], hitch.get('pso_precompiles', 0), hitch.get('systems', '') or '-', parts))
    if options.stacks:
        data_of = dict(runs)
        for key, row in ranked[:min(options.top, 5)]:
            lines += ['', 'Stacks of %s:' % key]
            for (name, stack), count in row['stacks'].most_common(options.stacks):
                frames = data_of[name]['frames']
                lines.append('  %d samples:' % count)
                for index in data_of[name]['stacks'][stack][:40]:
                    f = frames[index]
                    where = ' (%s:%s)' % (f['file'], f['line']) if f.get('file') else ''
                    lines.append('    %s%s' % (frame_name(f), where))
    text = '\n'.join(lines)
    print(text)
    if options.markdown:
        with open(options.markdown, 'w', encoding='utf-8') as handle:
            handle.write(text + '\n')
    if options.json:
        with open(options.json, 'w', encoding='utf-8') as handle:
            json.dump([{'cause': k, 'hitches': r['hitches'], 'total_ms': round(r['total_ms'], 2), 'worst_ms': round(r['worst_ms'], 2),
                        'sampled_ms': round(r['sampled_ms'], 1)} for k, r in ranked], handle, indent=1)


if __name__ == '__main__':
    main()
