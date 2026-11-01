[CmdletBinding()]
param(
    [ValidateSet('check', 'run', 'analyze', 'compare', 'help')]
    [string]$Command = 'help',
    [ValidateRange(5, 120)][int]$Seconds = 12,
    [int]$TargetProcessId = 0,
    [string]$OutputDirectory,
    [string]$ReportPath,
    [string]$BaselinePath,
    [switch]$Json,
    [double]$MaxPresentP95Ms = 8,
    [double]$MaxPresentMs = 25,
    [double]$MaxGapRatioPercent = 1,
    [double]$MaxCommitP95Ms = 5
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$repository = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$profileScript = Join-Path $PSScriptRoot 'profile.ps1'

# 一次指针采样必须在一个 60 Hz 帧（16.7 ms）内完成，否则密集 WM_MOUSEMOVE
# 会让拖拽反馈落后于指针。阈值默认按“还剩一半余量给合成与 DWM”设定。
# A pointer sample has to finish inside one 60 Hz frame (16.7 ms) or dense
# WM_MOUSEMOVE traffic makes drag feedback lag the pointer. Defaults leave
# roughly half of that budget to composition and DWM.

function Write-Line([string]$Text = '') {
    if (-not $Json) { [Console]::Out.WriteLine($Text) }
}

function Write-JsonFile($Value, [string]$Path) {
    $json = ConvertTo-Json -InputObject $Value -Depth 8
    [IO.File]::WriteAllText($Path, $json, (New-Object Text.UTF8Encoding($false)))
}

function Invoke-Profile([string[]]$Arguments) {
    $output = & powershell -NoProfile -ExecutionPolicy Bypass -File $profileScript @Arguments 2>&1
    if ($LASTEXITCODE -ne 0) {
        throw ("profile.ps1 {0} 失败 / failed: {1}" -f ($Arguments -join ' '), ($output -join ' '))
    }
    return ($output | Out-String).Trim()
}

function Get-Percentile([double[]]$Values, [double]$Percentile) {
    if (-not $Values -or $Values.Count -eq 0) { return $null }
    $sorted = @($Values | Sort-Object)
    if ($sorted.Count -eq 1) { return [double]$sorted[0] }
    $position = ($Percentile / 100.0) * ($sorted.Count - 1)
    $lower = [int][Math]::Floor($position)
    $upper = [int][Math]::Ceiling($position)
    if ($lower -eq $upper) { return [double]$sorted[$lower] }
    $weight = $position - $lower
    return [double]$sorted[$lower] * (1 - $weight) + [double]$sorted[$upper] * $weight
}

function Get-Median([double[]]$Values) { return Get-Percentile $Values 50 }

function Get-LatestCapture {
    $root = Join-Path $repository 'artifacts'
    if (-not (Test-Path -LiteralPath $root)) { return $null }
    $file = Get-ChildItem -LiteralPath $root -Recurse -Filter 'capture.json' -File -ErrorAction SilentlyContinue |
        Sort-Object LastWriteTimeUtc -Descending | Select-Object -First 1
    if ($file) { return $file.FullName }
    return $null
}

function Measure-DragSmoothness([string]$Path) {
    if (-not $Path) { throw '需要 -ReportPath，或先运行 run。 / ReportPath is required.' }
    $Path = [IO.Path]::GetFullPath($Path)
    if (-not (Test-Path -LiteralPath $Path)) { throw "找不到采集报告 / capture not found: $Path" }
    $capture = Get-Content -LiteralPath $Path -Raw -Encoding UTF8 | ConvertFrom-Json
    if ($capture.schemaVersion -ne 1) { throw '不支持的采集报告版本 / unsupported capture schema.' }
    if ($capture.captureMode -ne 'trace') {
        throw ('拖拽平滑度需要 -Mode trace 的时间线；本次为 {0}。/ Drag smoothness needs a trace capture.' -f $capture.captureMode)
    }

    $frames = New-Object System.Collections.Generic.List[object]
    $presents = New-Object System.Collections.Generic.List[object]
    $renders = New-Object System.Collections.Generic.List[object]
    $commits = New-Object System.Collections.Generic.List[object]
    $paints = New-Object System.Collections.Generic.List[object]
    $dirty = New-Object System.Collections.Generic.List[object]
    foreach ($event in $capture.events) {
        if ($event.module -eq 'drag') {
            if ($event.phase -eq 'item_frame' -or $event.phase -eq 'widget_frame') { $frames.Add($event) }
            elseif ($event.phase -eq 'present') { $presents.Add($event) }
            elseif ($event.phase -eq 'preview.render') { $renders.Add($event) }
        }
        elseif ($event.module -eq 'composition.shared' -and $event.phase -eq 'commit') { $commits.Add($event) }
        elseif ($event.module -eq 'desktop' -and $event.phase -eq 'paint') { $paints.Add($event) }
        elseif ($event.module -eq 'desktop' -and $event.phase -eq 'dirty_pixels') { $dirty.Add($event) }
    }

    if ($frames.Count -eq 0) {
        throw ('采集窗口内没有任何拖拽帧。请在脚本提示后按住桌面图标或组件真实拖动。' +
            ' / No drag frame was captured; drag an icon or widget while the capture runs.')
    }

    # 只分析承载拖拽帧最多的线程，避免把组件工作线程的采样混进来。
    $thread = ($frames | Group-Object -Property thread | Sort-Object Count -Descending)[0].Name
    $threadFrames = @($frames | Where-Object { $_.thread -eq $thread } | Sort-Object atMs)
    if ($threadFrames.Count -lt 2) { throw '拖拽帧不足两帧，无法计算间隔 / fewer than two drag frames.' }

    $windowStart = [double]$threadFrames[0].atMs
    $windowEnd = [double]$threadFrames[$threadFrames.Count - 1].atMs
    $windowSeconds = [Math]::Max(0.001, ($windowEnd - $windowStart) / 1000.0)

    # 两类间隔不是卡顿，必须剔除，否则会把“用户停顿”和“松手再抓起”当成掉帧：
    #  1) 跨会话：item_frame 的 correlation 是拖拽会话序号，换会话即换一次拖拽；
    #  2) 原地不动：value 打包了指针坐标，两端坐标相同说明用户按住了没动。
    # 采集缺少这些信息（旧构建）时退化为逐帧全量统计，结果偏悲观但不会漏报。
    $kCoordinateOffset = 1000000.0
    $kCoordinateShift = 4194304.0
    # 打包坐标最小约为 (0+1000000)*4194304 ≈ 4.19e12；旧构建的 value 恒为 1。
    $hasSampleData = @($threadFrames | Where-Object { [double]$_.value -gt 4096 }).Count -gt 0
    $decodePoint = {
        param($Frame)
        $packed = [double]$Frame.value
        [pscustomobject]@{
            session = [string]$Frame.correlation
            x = [Math]::Floor($packed / $kCoordinateShift) - $kCoordinateOffset
            y = ($packed % $kCoordinateShift) - $kCoordinateOffset
        }
    }

    $intervals = New-Object System.Collections.Generic.List[double]
    $stationaryIntervals = 0
    $crossSessionIntervals = 0
    $sessionCount = 0
    $lastSession = $null
    for ($index = 0; $index -lt $threadFrames.Count; ++$index) {
        $current = if ($hasSampleData) { & $decodePoint $threadFrames[$index] } else { $null }
        if ($null -ne $current) {
            if ($null -eq $lastSession -or $current.session -ne $lastSession) {
                ++$sessionCount
                $lastSession = $current.session
            }
        }
        if ($index -eq 0) { continue }
        if ($null -ne $current) {
            $previous = & $decodePoint $threadFrames[$index - 1]
            if ($current.session -ne $previous.session) { ++$crossSessionIntervals; continue }
            if ($current.x -eq $previous.x -and $current.y -eq $previous.y) {
                ++$stationaryIntervals
                continue
            }
        }
        $intervals.Add([double]$threadFrames[$index].atMs - [double]$threadFrames[$index - 1].atMs)
    }
    if ($sessionCount -eq 0) { $sessionCount = 1 }
    if ($intervals.Count -eq 0) {
        throw ('同一拖拽会话内没有发生位移的相邻采样，无法计算间隔。' +
            ' / No pointer movement inside a single drag session.')
    }
    $intervalArray = $intervals.ToArray()
    $intervalMedian = Get-Median $intervalArray
    $jankFloor = [Math]::Max(50.0, $intervalMedian * 3)
    $longIntervals = @($intervalArray | Where-Object { $_ -gt $jankFloor })
    $gapRatioPercent = 100.0 * $longIntervals.Count / $intervalArray.Count

    $inWindow = {
        param($Event) ([double]$Event.atMs -ge $windowStart) -and ([double]$Event.atMs -le $windowEnd)
    }
    $presentSelf = @($presents | Where-Object { & $inWindow $_ } | ForEach-Object { [double]$_.selfWallMs })
    $presentWall = @($presents | Where-Object { & $inWindow $_ } | ForEach-Object { [double]$_.wallMs })
    $renderSelf = @($renders | Where-Object { & $inWindow $_ } | ForEach-Object { [double]$_.selfWallMs })
    $commitSelf = @($commits | Where-Object { & $inWindow $_ } | ForEach-Object { [double]$_.selfWallMs })
    $paintInWindow = @($paints | Where-Object { & $inWindow $_ })
    $dirtyInWindow = @($dirty | Where-Object { & $inWindow $_ })

    $dirtyPixels = 0.0
    foreach ($item in $dirtyInWindow) { $dirtyPixels += [double]$item.value }

    $cpuPercent = $null
    $cpuGroup = @($capture.groups | Where-Object {
        $_.module -eq 'process' -and $_.phase -eq 'cpu_total_ms'
    })
    if ($cpuGroup.Count -eq 1 -and $cpuGroup[0].count -ge 2 -and $capture.logicalProcessors -gt 0) {
        $cpuWindow = [double]$cpuGroup[0].lastAtMs - [double]$cpuGroup[0].firstAtMs
        if ($cpuWindow -gt 0) {
            $cpuPercent = 100.0 * ([double]$cpuGroup[0].max - [double]$cpuGroup[0].min) /
                $cpuWindow / [double]$capture.logicalProcessors
        }
    }

    $metrics = [ordered]@{
        dragFrameCount      = $threadFrames.Count
        dragSessionCount    = $sessionCount
        stationaryIntervals = $stationaryIntervals
        crossSessionIntervals = $crossSessionIntervals
        dragWindowSeconds   = [Math]::Round($windowSeconds, 3)
        samplingHz          = [Math]::Round($threadFrames.Count / $windowSeconds, 1)
        intervalMedianMs    = [Math]::Round($intervalMedian, 2)
        intervalP95Ms       = [Math]::Round((Get-Percentile $intervalArray 95), 2)
        intervalMaxMs       = [Math]::Round((Get-Percentile $intervalArray 100), 2)
        longGapCount        = $longIntervals.Count
        longGapRatioPercent = [Math]::Round($gapRatioPercent, 2)
        longGapThresholdMs  = [Math]::Round($jankFloor, 2)
        presentCount        = $presentSelf.Count
        presentMedianMs     = if ($presentSelf.Count) { [Math]::Round((Get-Median $presentSelf), 2) } else { $null }
        presentP95Ms        = if ($presentSelf.Count) { [Math]::Round((Get-Percentile $presentSelf 95), 2) } else { $null }
        presentMaxMs        = if ($presentSelf.Count) { [Math]::Round((Get-Percentile $presentSelf 100), 2) } else { $null }
        presentWallP95Ms    = if ($presentWall.Count) { [Math]::Round((Get-Percentile $presentWall 95), 2) } else { $null }
        previewRenderCount  = $renderSelf.Count
        previewRenderP95Ms  = if ($renderSelf.Count) { [Math]::Round((Get-Percentile $renderSelf 95), 2) } else { $null }
        commitCount         = $commitSelf.Count
        commitP95Ms         = if ($commitSelf.Count) { [Math]::Round((Get-Percentile $commitSelf 95), 2) } else { $null }
        commitMaxMs         = if ($commitSelf.Count) { [Math]::Round((Get-Percentile $commitSelf 100), 2) } else { $null }
        desktopPaintCount   = $paintInWindow.Count
        desktopDirtyPixels  = [Math]::Round($dirtyPixels, 0)
        processCpuPercent   = if ($null -ne $cpuPercent) { [Math]::Round($cpuPercent, 2) } else { $null }
        droppedEvents       = $capture.droppedEvents
    }

    $verdicts = New-Object System.Collections.Generic.List[object]
    $addVerdict = {
        param([string]$Name, $Value, [string]$Threshold, [string]$Status, [string]$Note)
        $verdicts.Add([pscustomobject][ordered]@{
            metric = $Name; value = $Value; threshold = $Threshold; status = $Status; note = $Note
        })
    }
    $statusOf = {
        param([double]$Value, [double]$Warn, [double]$Fail)
        if ($Value -gt $Fail) { return 'FAIL' } elseif ($Value -gt $Warn) { return 'WARN' } else { return 'PASS' }
    }

    if ($threadFrames.Count -lt 60 -or $windowSeconds -lt 2) {
        & $addVerdict 'dragFrameCount' $threadFrames.Count '>= 60 帧 / frames 且 >= 2 秒' 'FAIL' '样本不足，无法判断平滑度'
    }
    if ($null -ne $metrics.presentP95Ms) {
        & $addVerdict 'presentP95Ms' $metrics.presentP95Ms "< $MaxPresentP95Ms ms" `
            (& $statusOf $metrics.presentP95Ms $MaxPresentP95Ms ($MaxPresentP95Ms * 2)) '每采样点同步提交耗时的 95 分位'
        & $addVerdict 'presentMaxMs' $metrics.presentMaxMs "< $MaxPresentMs ms" `
            (& $statusOf $metrics.presentMaxMs $MaxPresentMs ($MaxPresentMs * 2)) '最坏单帧同步提交耗时'
    }
    & $addVerdict 'longGapRatioPercent' $metrics.longGapRatioPercent "< $MaxGapRatioPercent %" `
        (& $statusOf $metrics.longGapRatioPercent $MaxGapRatioPercent ($MaxGapRatioPercent * 5)) `
        ("采样间隔超过 {0} ms 的比例，代表指针反馈断档" -f $metrics.longGapThresholdMs)
    if ($null -ne $metrics.commitP95Ms) {
        & $addVerdict 'commitP95Ms' $metrics.commitP95Ms "< $MaxCommitP95Ms ms" `
            (& $statusOf $metrics.commitP95Ms $MaxCommitP95Ms ($MaxCommitP95Ms * 2)) 'DComp Commit 耗时的 95 分位'
    }
    if ($capture.droppedEvents -gt 0) {
        & $addVerdict 'droppedEvents' $capture.droppedEvents '0' 'WARN' '时间线已截断，帧数与间隔为下界'
    }

    $overall = 'PASS'
    foreach ($verdict in $verdicts) {
        if ($verdict.status -eq 'FAIL') { $overall = 'FAIL'; break }
        if ($verdict.status -eq 'WARN') { $overall = 'WARN' }
    }

    return [pscustomobject][ordered]@{
        schemaVersion = 1
        capture = $Path
        hostVersion = $capture.hostVersion
        processId = $capture.processId
        captureMode = $capture.captureMode
        overall = $overall
        metrics = [pscustomobject]$metrics
        verdicts = $verdicts
        note = ('作用域自耗时来自插桩后的观测值，不是 GPU/DWM 呈现时间；' +
            '本脚本证明同步指针反馈预算与采样连续性，不替代实机视觉验收。')
    }
}

function Show-Report($Report) {
    Write-Line ''
    Write-Line ('采集 / capture : {0}' -f $Report.capture)
    Write-Line ('宿主 / host    : {0}  pid={1}' -f $Report.hostVersion, $Report.processId)
    $m = $Report.metrics
    Write-Line ''
    Write-Line '拖拽指标 / drag metrics'
    Write-Line ('  拖拽帧        {0,6} 帧，窗口 {1} 秒，采样 {2} Hz' -f $m.dragFrameCount, $m.dragWindowSeconds, $m.samplingHz)
    Write-Line ('  采样间隔      median {0} ms / p95 {1} ms / max {2} ms' -f $m.intervalMedianMs, $m.intervalP95Ms, $m.intervalMaxMs)
    Write-Line ('  长间隔        {0} 次（{1} %，阈值 {2} ms）' -f $m.longGapCount, $m.longGapRatioPercent, $m.longGapThresholdMs)
    Write-Line ('  每帧提交      median {0} ms / p95 {1} ms / max {2} ms（含子作用域 p95 {3} ms）' -f `
        $m.presentMedianMs, $m.presentP95Ms, $m.presentMaxMs, $m.presentWallP95Ms)
    Write-Line ('  虚影重绘      {0} 次，p95 {1} ms' -f $m.previewRenderCount, $m.previewRenderP95Ms)
    Write-Line ('  DComp Commit  {0} 次，p95 {1} ms / max {2} ms' -f $m.commitCount, $m.commitP95Ms, $m.commitMaxMs)
    Write-Line ('  桌面重绘      {0} 次，脏像素合计 {1}' -f $m.desktopPaintCount, $m.desktopDirtyPixels)
    Write-Line ('  进程 CPU      {0} %' -f $(if ($null -ne $m.processCpuPercent) { $m.processCpuPercent } else { 'n/a' }))
    Write-Line ''
    Write-Line '判定 / verdict'
    foreach ($verdict in $Report.verdicts) {
        Write-Line ('  [{0}] {1,-22} {2,-10} 期望 {3}' -f $verdict.status, $verdict.metric, $verdict.value, $verdict.threshold)
    }
    Write-Line ''
    Write-Line ('结论 / overall : {0}' -f $Report.overall)
    Write-Line ('说明 / note    : {0}' -f $Report.note)
}

function Show-Comparison($Baseline, $Current) {
    $rows = @(
        @('samplingHz', '采样频率 / Hz', 'higher'),
        @('intervalP95Ms', '采样间隔 p95 / ms', 'lower'),
        @('intervalMaxMs', '采样间隔 max / ms', 'lower'),
        @('longGapRatioPercent', '长间隔比例 / %', 'lower'),
        @('presentP95Ms', '每帧提交 p95 / ms', 'lower'),
        @('presentMaxMs', '每帧提交 max / ms', 'lower'),
        @('commitP95Ms', 'DComp Commit p95 / ms', 'lower'),
        @('desktopPaintCount', '桌面重绘次数', 'lower'),
        @('processCpuPercent', '进程 CPU / %', 'lower')
    )
    Write-Line ''
    Write-Line ('基线 / baseline : {0} ({1})' -f $Baseline.capture, $Baseline.overall)
    Write-Line ('当前 / current  : {0} ({1})' -f $Current.capture, $Current.overall)
    Write-Line ''
    Write-Line ('{0,-24} {1,12} {2,12} {3,10}' -f '指标 / metric', 'baseline', 'current', 'delta')
    foreach ($row in $rows) {
        $name = $row[0]
        $before = $Baseline.metrics.$name
        $after = $Current.metrics.$name
        if ($null -eq $before -or $null -eq $after) { continue }
        $delta = [double]$after - [double]$before
        Write-Line ('{0,-24} {1,12} {2,12} {3,10}' -f $row[1], $before, $after, ('{0:0.##}' -f $delta))
    }
    Write-Line ''
    Write-Line ('结论 / overall : {0} -> {1}' -f $Baseline.overall, $Current.overall)
    Write-Line ('注意 / caveat  : 只在同一机器、显示器配置与相同拖拽路径下可比。')
}

function Invoke-Run {
    $status = Invoke-Profile @('status') | ConvertFrom-Json
    if ($status.state -ne 'idle') {
        throw ('宿主正在采集（state={0}），请先结束该会话。/ host is busy.' -f $status.state)
    }
    $hostPid = if ($TargetProcessId -ne 0) { $TargetProcessId } else { [int]$status.processId }
    $directory = $OutputDirectory
    if (-not $directory) {
        $stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
        $directory = Join-Path $repository (".codex-probes\drag-smoothness\{0}-{1}" -f $stamp, $hostPid)
    }
    $directory = [IO.Path]::GetFullPath($directory)
    [IO.Directory]::CreateDirectory($directory) | Out-Null

    if (-not $Json) {
        Write-Line ''
        Write-Line '=============================================================='
        Write-Line ("  拖拽平滑度采集即将开始，共 {0} 秒" -f $Seconds)
        Write-Line ''
        Write-Line '  请准备好后：'
        Write-Line '   1) 按住一个桌面图标（或组件）真实拖动'
        Write-Line '   2) 快速来回甩动鼠标，覆盖跨格、跨页和掠过 Dock/组件的路径'
        Write-Line '   3) 不要只在原地小幅度晃动'
        Write-Line ''
        Write-Line '  脚本无法代替你操作桌面，必须由你实际执行拖拽。'
        Write-Line '=============================================================='
        Write-Line ''
    }

    $startOutput = Invoke-Profile @('start', '-Seconds', [string]$Seconds, '-Mode', 'trace',
        '-TargetProcessId', [string]$hostPid, '-OutputDirectory', $directory) | ConvertFrom-Json
    $session = $startOutput.session
    $capturePath = $startOutput.report
    $deadline = [DateTime]::UtcNow.AddSeconds($Seconds + 40)
    $announced = $false
    while ([DateTime]::UtcNow -lt $deadline) {
        if (Test-Path -LiteralPath $capturePath) { break }
        if (-not $announced -and -not $Json) {
            Write-Line '>>> 现在开始拖拽 / start dragging now'
            $announced = $true
        }
        Start-Sleep -Milliseconds 250
    }
    if (-not (Test-Path -LiteralPath $capturePath)) {
        try { Invoke-Profile @('stop', '-Session', $session) | Out-Null } catch { }
        throw '等待采集报告超时 / timed out waiting for the capture report.'
    }
    Invoke-Profile @('report', '-ReportPath', $capturePath) | Out-Null
    return Measure-DragSmoothness $capturePath
}

function Show-Help {
    Write-Line @'
拖拽平滑度测试 / drag smoothness probe

  scripts\drag_smoothness.bat check
      检查宿主是否在运行、控制协议是否可用，不开启采集。

  scripts\drag_smoothness.bat run -Seconds 12
      采集一段 trace 时间线，提示后由你实际拖拽，结束后自动给出判定。

  scripts\drag_smoothness.bat analyze -ReportPath <capture.json>
      离线分析已有采集；省略 -ReportPath 时取 artifacts 下最新的采集。

  scripts\drag_smoothness.bat compare -BaselinePath <旧> -ReportPath <新>
      对比两次拖拽的关键指标。

  可选：-TargetProcessId <pid> -OutputDirectory <目录> -Json
        -MaxPresentP95Ms 8 -MaxPresentMs 25 -MaxGapRatioPercent 1 -MaxCommitP95Ms 5

退出码 / exit codes: 0 通过, 2 有告警, 1 失败或参数错误。
阈值只衡量同步指针反馈预算与采样连续性，不替代实机视觉验收。
'@
}

try {
    switch ($Command) {
        'help' { Show-Help; exit 0 }
        'check' {
            $status = Invoke-Profile @('status') | ConvertFrom-Json
            $exe = (Get-Process -Id $status.processId).Path
            $result = [pscustomobject][ordered]@{
                state = $status.state; processId = $status.processId
                executable = $exe; executableSha256 = (Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash
                protocol = 'v1'; supportsCaptureModes = $true
            }
            if ($Json) { $result | ConvertTo-Json -Compress } else {
                Write-Line ("宿主 / host  : pid={0} state={1}" -f $result.processId, $result.state)
                Write-Line ("可执行 / exe : {0}" -f $result.executable)
                Write-Line ("SHA-256      : {0}" -f $result.executableSha256)
                Write-Line '控制协议 v2 可用，可以直接运行 run。'
            }
            exit 0
        }
        'analyze' {
            $path = if ($ReportPath) { $ReportPath } else { Get-LatestCapture }
            if (-not $path) { throw 'artifacts 下没有采集报告，请先运行 run。 / no capture found.' }
            if (-not $ReportPath) { Write-Line ("未指定报告，使用最新采集 / using latest: {0}" -f $path) }
            $result = Measure-DragSmoothness $path
            if ($Json) { $result | ConvertTo-Json -Depth 8 } else { Show-Report $result }
            $jsonPath = Join-Path (Split-Path -Parent ([IO.Path]::GetFullPath($path))) 'drag-smoothness.json'
            Write-JsonFile $result $jsonPath
            if (-not $Json) { Write-Line ("报告 JSON / json : {0}" -f $jsonPath) }
            exit $(if ($result.overall -eq 'FAIL') { 1 } elseif ($result.overall -eq 'WARN') { 2 } else { 0 })
        }
        'compare' {
            if (-not $BaselinePath -or -not $ReportPath) {
                throw 'compare 需要 -BaselinePath 与 -ReportPath。 / both paths are required.'
            }
            $before = Measure-DragSmoothness $BaselinePath
            $after = Measure-DragSmoothness $ReportPath
            if ($Json) {
                [pscustomobject]@{ baseline = $before; current = $after } | ConvertTo-Json -Depth 8
            }
            else { Show-Comparison $before $after }
            exit $(if ($after.overall -eq 'FAIL') { 1 } elseif ($after.overall -eq 'WARN') { 2 } else { 0 })
        }
        'run' {
            $result = Invoke-Run
            if ($Json) { $result | ConvertTo-Json -Depth 8 } else { Show-Report $result }
            $jsonPath = Join-Path (Split-Path -Parent ([IO.Path]::GetFullPath($result.capture))) 'drag-smoothness.json'
            Write-JsonFile $result $jsonPath
            if (-not $Json) { Write-Line ("报告 JSON / json : {0}" -f $jsonPath) }
            exit $(if ($result.overall -eq 'FAIL') { 1 } elseif ($result.overall -eq 'WARN') { 2 } else { 0 })
        }
    }
} catch {
    [Console]::Error.WriteLine($_.Exception.Message)
    exit 1
}
