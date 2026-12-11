[CmdletBinding()]
param(
    [string]$RepositoryRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')),
    [ValidateSet('Debug', 'Release')]
    [string]$Configuration = 'Release'
)

$ErrorActionPreference = 'Stop'

function Assert-Condition {
    param([bool]$Condition, [string]$Message)
    if (-not $Condition) { throw $Message }
}

try {
    $solutionPath = Join-Path $RepositoryRoot 'A0CameraStitcher.M3.slnx'
    $foundationTestExecutable = Join-Path $RepositoryRoot "tests/m3/FoundationTests/bin/$Configuration/net10.0/A0CameraStitcher.M3.FoundationTests.exe"
    $operatorShellTestExecutable = Join-Path $RepositoryRoot "tests/m3/OperatorShellTests/bin/$Configuration/net10.0-windows/A0CameraStitcher.M3.OperatorShellTests.exe"
    $dualCameraFlowTestExecutable = Join-Path $RepositoryRoot "tests/m3/DualCameraFlowTests/bin/$Configuration/net10.0/A0CameraStitcher.M3.DualCameraFlowTests.exe"
    $shellProject = Join-Path $RepositoryRoot 'src/m3/OperatorShell/A0CameraStitcher.M3.OperatorShell.csproj'
    $windowPath = Join-Path $RepositoryRoot 'src/m3/OperatorShell/MainWindow.xaml'
    $viewModelPath = Join-Path $RepositoryRoot 'src/m3/OperatorShell/ViewModels/OperatorShellViewModel.cs'
    $hardwareWindowPath = Join-Path $RepositoryRoot 'src/m3/OperatorShell/HardwareSingleCameraWindow.xaml'
    $hardwareViewModelPath = Join-Path $RepositoryRoot 'src/m3/OperatorShell/ViewModels/HardwareSingleCameraViewModel.cs'
    $dualCompositionPath = Join-Path $RepositoryRoot 'src/m3/OperatorShell/DualCameraProductComposition.cs'
    # OperatorShell.csproj の BuildM2Adapter と Test-DualCameraWpfFlow.ps1 が使うのと同じ
    # ディレクトリを共有する。専用ディレクトリを持つと、同じ入力から同じアダプタを
    # もう一度フルコンパイルすることになる（GitHub Issue #28）。下の cmake 呼び出しは
    # 残してあり、csproj 側が増分判定で飛ばされた場合でもアダプタの存在を保証する。
    $nativeBuildDirectory = Join-Path $RepositoryRoot 'build/wpf-m2-adapter'

    $dotnet = Get-Command dotnet -ErrorAction Stop
    & $dotnet.Source build $solutionPath --configuration $Configuration --nologo --maxcpucount:1 --nodeReuse:false -p:UseSharedCompilation=false
    if ($LASTEXITCODE -ne 0) { throw "M3 simulated solution build failed with exit code $LASTEXITCODE." }

    Assert-Condition (Test-Path -LiteralPath $foundationTestExecutable -PathType Leaf) 'M3 foundation test executable was not produced by the solution build.'
    $testOutput = & $foundationTestExecutable 2>&1
    if ($LASTEXITCODE -ne 0) { throw "M3 foundation tests failed: $($testOutput -join [Environment]::NewLine)" }
    $foundationPassLines = @($testOutput | Where-Object { $_ -match '^PASS ' })
    Assert-Condition ($foundationPassLines.Count -gt 0) 'M3 foundation tests did not emit any PASS result.'
    $foundationSummary = @($testOutput | Where-Object { $_ -match '^Foundation tests: (\d+)/(\d+) passed\.$' }) | Select-Object -Last 1
    Assert-Condition ($null -ne $foundationSummary) 'M3 foundation test summary is missing.'
    if ($foundationSummary -notmatch '^Foundation tests: (\d+)/(\d+) passed\.$') { throw 'M3 foundation test summary is malformed.' }
    Assert-Condition ([int]$Matches[1] -eq $foundationPassLines.Count -and [int]$Matches[2] -eq $foundationPassLines.Count) 'M3 foundation test summary does not match emitted PASS lines.'

    $cmake = Get-Command cmake -ErrorAction Stop
    & $cmake.Source -S $RepositoryRoot -B $nativeBuildDirectory -A x64
    if ($LASTEXITCODE -ne 0) { throw "M2 adapter configure failed with exit code $LASTEXITCODE." }
    & $cmake.Source --build $nativeBuildDirectory --config $Configuration --target A0CameraStitcher.M2Adapter -- /m:1
    if ($LASTEXITCODE -ne 0) { throw "M2 adapter build failed with exit code $LASTEXITCODE." }
    $m2AdapterPath = Join-Path $nativeBuildDirectory "$Configuration/A0CameraStitcher.M2Adapter.exe"
    Assert-Condition (Test-Path -LiteralPath $m2AdapterPath -PathType Leaf) 'M2 adapter executable was not produced.'

    $previousAdapterPath = $env:A0_M2_ADAPTER_PATH
    try {
        $env:A0_M2_ADAPTER_PATH = $m2AdapterPath
        Assert-Condition (Test-Path -LiteralPath $dualCameraFlowTestExecutable -PathType Leaf) 'DualCamera flow test executable was not produced by the solution build.'
        $dualCameraFlowOutput = & $dualCameraFlowTestExecutable 2>&1
        if ($LASTEXITCODE -ne 0) { throw "DualCamera flow tests failed: $($dualCameraFlowOutput -join [Environment]::NewLine)" }
        $dualCameraPassLines = @($dualCameraFlowOutput | Where-Object { $_ -match '^PASS ' })
        Assert-Condition ($dualCameraPassLines.Count -gt 0) 'DualCamera flow tests did not emit any PASS result.'
        $dualCameraSummary = @($dualCameraFlowOutput | Where-Object { $_ -match '^DualCamera flow tests: (\d+)/(\d+) passed\.$' }) | Select-Object -Last 1
        Assert-Condition ($null -ne $dualCameraSummary) 'DualCamera flow test summary is missing.'
        if ($dualCameraSummary -notmatch '^DualCamera flow tests: (\d+)/(\d+) passed\.$') { throw 'DualCamera flow test summary is malformed.' }
        Assert-Condition ([int]$Matches[1] -eq $dualCameraPassLines.Count -and [int]$Matches[2] -eq $dualCameraPassLines.Count) 'DualCamera flow test summary does not match emitted PASS lines.'

        Assert-Condition (Test-Path -LiteralPath $operatorShellTestExecutable -PathType Leaf) 'M3 operator shell test executable was not produced by the solution build.'
        $conditionsWindowOutput = & $operatorShellTestExecutable --saved-evaluation-conditions-window 2>&1
        if ($LASTEXITCODE -ne 0) { throw "Saved evaluation conditions window contracts failed: $($conditionsWindowOutput -join [Environment]::NewLine)" }
        Assert-Condition (@($conditionsWindowOutput | Where-Object { $_ -match '^PASS saved evaluation conditions window,' }).Count -eq 1) 'Saved evaluation conditions window contracts did not report success.'
        $wpdCaptureWindowOutput = & $operatorShellTestExecutable --wpd-capture-screen 2>&1
        if ($LASTEXITCODE -ne 0) { throw "Stage 3 capture screen contracts failed: $($wpdCaptureWindowOutput -join [Environment]::NewLine)" }
        Assert-Condition (@($wpdCaptureWindowOutput | Where-Object { $_ -match '^PASS the Stage 3 capture,' }).Count -eq 1) 'Stage 3 capture screen contracts did not report success.'
        $operatorShellTestOutput = & $operatorShellTestExecutable 2>&1
        if ($LASTEXITCODE -ne 0) { throw "M3 operator shell tests failed: $($operatorShellTestOutput -join [Environment]::NewLine)" }
        $operatorPassLines = @($operatorShellTestOutput | Where-Object { $_ -match '^PASS ' })
        Assert-Condition ($operatorPassLines.Count -gt 0) 'M3 operator shell tests did not emit any PASS result.'
        $operatorSummary = @($operatorShellTestOutput | Where-Object { $_ -match '^Operator shell tests: (\d+)/(\d+) passed\.$' }) | Select-Object -Last 1
        Assert-Condition ($null -ne $operatorSummary) 'M3 operator shell test summary is missing.'
        if ($operatorSummary -notmatch '^Operator shell tests: (\d+)/(\d+) passed\.$') { throw 'M3 operator shell test summary is malformed.' }
        Assert-Condition ([int]$Matches[1] -eq $operatorPassLines.Count -and [int]$Matches[2] -eq $operatorPassLines.Count) 'M3 operator shell test summary does not match emitted PASS lines.'
        # The summary is derived from the PASS lines themselves, so the comparison above cannot catch a check
        # that stopped reporting. Pin the PASS count to the structure of Program.cs: the WPF contract check (1),
        # one PASS per top-level try block, and one PASS per top-level RunScenarioAsync call. Every try block
        # needs its catch, which is checked first so an unbalanced edit is reported as such. A block that
        # prints two PASS lines or none changes the count, and this derivation has to be updated with it.
        # remaining= in every UNRUN report means the number of checks after the one that stopped the run, where a
        # check is a top-level try block or a top-level RunScenarioAsync call (each ends in one PASS line). It is
        # derived from the structure below and compared with each literal, so adding a check without updating the
        # literals fails here instead of leaving a stale count (issue #236).
        $operatorProgramText = Get-Content -Raw -LiteralPath (Join-Path $RepositoryRoot 'tests/m3/OperatorShellTests/Program.cs')
        $tryCount = ([regex]::Matches($operatorProgramText, '(?m)^try[ \t]*\r?$')).Count
        $catchCount = ([regex]::Matches($operatorProgramText, '(?m)^catch\b')).Count
        $scenarioCount = ([regex]::Matches($operatorProgramText, '(?m)^if \(await WpfCommandTestRunner\.RunScenarioAsync\(')).Count
        Assert-Condition ($tryCount -eq $catchCount) "Program.cs top-level try/catch count mismatch ($tryCount/$catchCount)."
        $operatorSourceCheckCount = 1 + $tryCount + $scenarioCount
        Assert-Condition ($operatorPassLines.Count -eq $operatorSourceCheckCount) "M3 operator shell tests emitted $($operatorPassLines.Count) PASS lines, expected $operatorSourceCheckCount (1 WPF contract + $tryCount top-level try + $scenarioCount top-level RunScenarioAsync) in Program.cs."
        $operatorCheckMatches = @([regex]::Matches($operatorProgramText, '(?m)^(?:try[ \t]*\r?$|if \(await WpfCommandTestRunner\.RunScenarioAsync\()'))
        Assert-Condition ($operatorCheckMatches.Count -eq $tryCount + $scenarioCount) 'The check pattern must match exactly the top-level try blocks and RunScenarioAsync calls.'
        # The WPF contract check runs first and its failure stops everything after it: every try block and scenario.
        $expectedEarlyRemaining = $operatorCheckMatches.Count
        Assert-Condition ($operatorProgramText.Contains("UNRUN runner=normal remaining=$expectedEarlyRemaining reason=lifetime-contract-failure")) "The early UNRUN remaining count in Program.cs is stale; it must be $expectedEarlyRemaining (every top-level try block and RunScenarioAsync call)."
        for ($checkIndex = 0; $checkIndex -lt $operatorCheckMatches.Count; $checkIndex++) {
            $checkMatch = $operatorCheckMatches[$checkIndex]
            if (-not $checkMatch.Value.StartsWith('if')) { continue }
            $scenarioRemaining = [regex]::Match($operatorProgramText.Substring($checkMatch.Index), 'remaining: (\d+)\)')
            Assert-Condition $scenarioRemaining.Success "A RunScenarioAsync call at character $($checkMatch.Index) in Program.cs has no 'remaining:' argument."
            $expectedScenarioRemaining = $operatorCheckMatches.Count - $checkIndex - 1
            Assert-Condition ([int]$scenarioRemaining.Groups[1].Value -eq $expectedScenarioRemaining) "The RunScenarioAsync call at character $($checkMatch.Index) in Program.cs has remaining: $($scenarioRemaining.Groups[1].Value); it must be $expectedScenarioRemaining (the number of checks after it)."
        }
    }
    finally {
        $env:A0_M2_ADAPTER_PATH = $previousAdapterPath
    }

    [xml]$shellProjectXml = Get-Content -Raw -LiteralPath $shellProject
    Assert-Condition ($shellProjectXml.Project.PropertyGroup.TargetFramework -eq 'net10.0-windows') 'Operator shell must target net10.0-windows.'
    Assert-Condition ($shellProjectXml.Project.PropertyGroup.UseWPF -eq 'true') 'Operator shell must keep UseWPF enabled.'
    $packageReferences = @($shellProjectXml.SelectNodes('//PackageReference'))
    Assert-Condition ($packageReferences.Count -eq 0) 'Operator shell must not add external NuGet packages.'

    [xml]$windowXml = Get-Content -Raw -LiteralPath $windowPath
    $windowText = Get-Content -Raw -LiteralPath $windowPath
    $viewModelText = Get-Content -Raw -LiteralPath $viewModelPath
    Assert-Condition ($windowXml.Window.Title -eq '{Binding WindowTitle}' -and $viewModelText.Contains('public const string SimulationBanner = "模擬動作（実機未接続）"') -and $viewModelText.Contains('public string WindowTitle')) 'Window title must keep its runtime banner binding and explicit simulation banner.'
    Assert-Condition ($windowText.Contains('AutomationProperties.Name="{Binding WindowAutomationName}"') -and $viewModelText.Contains('public string WindowAutomationName')) 'Window accessibility name must keep its runtime environment binding.'
    foreach ($marker in @('模擬動作（実機未接続）', 'NO AUTO RETRY', '模擬動作のライブ表示（実画像ではありません）', 'FailedPartial', '新しい撮影を準備', '確認なし', 'read-only', '1台構成', '2台構成', 'SelectedOperatingMode', 'CaptureButtonText')) {
        Assert-Condition (($windowText + $viewModelText).Contains($marker)) "Operator shell is missing required marker: $marker"
    }
    Assert-Condition ($viewModelText.Contains('ISimulatedTransactionService')) 'Operator shell must retain the SingleCamera and diagnostic simulated transaction facade.'
    Assert-Condition ($viewModelText.Contains('if (!result.Simulation')) 'Operator shell must reject results without the simulation flag.'
    Assert-Condition ($viewModelText.Contains('OperatorActionAvailability')) 'Operator actions must be controlled by one availability contract.'
    Assert-Condition ($viewModelText.Contains('TransactionStartCount++')) 'Capture start count must be observable for duplicate-start validation.'
    Assert-Condition ($viewModelText.Contains('SimulatedWorkflowScenario')) 'Diagnostic capture failures must remain routed through the simulated facade.'
    Assert-Condition ($viewModelText.Contains('SimulatedWorkflowScenario.FailLiveViewStop')) 'Live View stop failure must remain routed through the durable simulated transaction facade.'
    Assert-Condition ($windowText.Contains('AutomationProperties.LiveSetting="Assertive"')) 'Blocking and result announcements must expose an assertive accessibility live region.'
    Assert-Condition (-not $viewModelText.Contains('DllImport')) 'Operator shell must not invoke native camera APIs.'

    foreach ($marker in @('ISimulatedLiveViewFramePump', 'SimulatedFramePatternOptions', 'StageCompositeLiveImage', 'StageCompositeStillImage', 'StageSingleLiveImage', 'IsSimulatedFrameSourceAvailable')) {
        Assert-Condition ($viewModelText.Contains($marker)) "Operator shell is missing required SIMULATED frame-source marker: $marker"
    }
    Assert-Condition ($viewModelText.Contains('!frame.Simulation') -and $viewModelText.Contains('!IsLiveViewActive')) 'Operator shell must guard applied SIMULATED live view frames the same way it guards capture results.'
    foreach ($marker in @('疑似LVフレームソース パターン切替', 'StageCompositeLiveImage', 'StageCompositeStillImage', 'StageSingleLiveImage')) {
        Assert-Condition ($windowText.Contains($marker)) "Operator shell window is missing required SIMULATED frame-source binding/marker: $marker"
    }

    foreach ($marker in @('TargetX', 'TargetY', 'MoveTargetByStageDrag', 'MoveTargetByLoupeDrag', 'TargetFineDragScale', 'LoupeCameraAlias', 'LoupeImage', 'IsLoupeSourceLive', 'LoupeFreshnessText')) {
        Assert-Condition ($viewModelText.Contains($marker)) "Operator shell is missing required target reticle / loupe marker (issue #30): $marker"
    }
    foreach ($marker in @('共通ターゲット□', '拡大エリア', 'LoupeDisplayArea', 'StageDisplayArea', 'FractionToMarginConverter')) {
        Assert-Condition ($windowText.Contains($marker)) "Operator shell window is missing required target reticle / loupe binding/marker (issue #30): $marker"
    }
    # 機体照合オーバーレイ（issue #62・ADR-0025）
    foreach ($marker in @('機体照合（CAM-A / CAM-B の割当）', 'DualBinding.IsOverlayVisible', 'DualBinding.ShowCandidateCommand', 'DualBinding.AssignCameraACommand', 'DualBinding.AssignCameraBCommand', 'DualBinding.CompleteBindingCommand', 'DualBinding.ResidualRiskText', 'DualBinding.InvalidationText', 'DualBinding.OverlayAutomationName', 'DualBinding.IsNotShutdownBlocked', '機体照合を表示（模擬）')) {
        Assert-Condition (($windowText + $viewModelText).Contains($marker)) "Operator shell is missing required dual binding overlay binding/marker (issue #62): $marker"
    }
    # キーボードだけで到達できることと、読み上げ名が付いていることを markup 段で固定する。
    # WPF の Button は既定で Focusable かつ IsTabStop なので、守るべきなのは
    # 「それを打ち消していないこと」と「名前が付いていること」の2点。
    # The root name follows the state (issue #225): the assignment wording lives in the view model next to
    # the window-close wording, and the root binds to it.
    $bindingOverlayNode = @($windowXml.SelectNodes('//*[@*[local-name()="AutomationProperties.Name" and contains(., "DualBinding.OverlayAutomationName")]]')) | Select-Object -First 1
    Assert-Condition ($null -ne $bindingOverlayNode) 'The dual binding overlay must expose an accessibility name on its root (issue #62).'
    Assert-Condition ((Get-Content -Raw -LiteralPath (Join-Path $RepositoryRoot 'src/m3/OperatorShell/ViewModels/DualBindingViewModel.cs')).Contains('"機体照合（CAM-A / CAM-B の割当）"')) 'The dual binding view model must keep the assignment wording of the overlay accessibility name (issue #62).'
    # While window close waits for the Agent (issue #225), the residual-risk text and the start button are hidden.
    foreach ($hiddenWhileBlocked in @('機体照合の残留リスク', '機体照合を開始する')) {
        $hiddenNode = @($bindingOverlayNode.SelectNodes(('.//*[@*[local-name()="AutomationProperties.Name" and .="{0}"]]' -f $hiddenWhileBlocked))) | Select-Object -First 1
        Assert-Condition ($null -ne $hiddenNode -and $hiddenNode.GetAttribute('Visibility').Contains('DualBinding.IsNotShutdownBlocked')) "The overlay element '$hiddenWhileBlocked' must be hidden while shutdown is blocked (issue #225)."
    }
    $bindingButtons = @($bindingOverlayNode.SelectNodes('.//*[local-name()="Button"]'))
    Assert-Condition ($bindingButtons.Count -ge 4) "The dual binding overlay must offer its actions as focusable buttons (issue #62); found $($bindingButtons.Count)."
    foreach ($button in $bindingButtons) {
        $automationName = $button.GetAttribute('AutomationProperties.Name')
        Assert-Condition (-not [string]::IsNullOrWhiteSpace($automationName)) 'Every dual binding overlay button must carry an AutomationProperties.Name for screen readers (issue #62).'
        Assert-Condition ($button.GetAttribute('IsTabStop') -ne 'False') 'A dual binding overlay button must never be removed from the tab order (issue #62).'
        Assert-Condition ($button.GetAttribute('Focusable') -ne 'False') 'A dual binding overlay button must never be made unfocusable (issue #62).'
    }
    Assert-Condition ($windowText.Contains('AutomationProperties.LiveSetting="Assertive"')) 'The binding invalidation notice must announce itself assertively (issue #62).'
    # Window-close "confirming" indicator (issue #228). It must not live inside the binding overlay (the close control
    # is reachable under every overlay, and the indicator also shows when the binding overlay does not, for example once
    # the binding is Ready), its text must be the announced live region (an explicit AutomationProperties.Name on
    # it would replace the text for a screen reader), and the code-behind must raise it before disabling the window.
    $confirmingNode = @($windowXml.SelectNodes('//*[@*[local-name()="Visibility" and contains(., "DualBinding.IsShutdownConfirming")]]')) | Select-Object -First 1
    Assert-Condition ($null -ne $confirmingNode) 'The window must bind an indicator to DualBinding.IsShutdownConfirming (issue #228).'
    Assert-Condition ($null -eq $confirmingNode.SelectSingleNode('ancestor::*[@*[local-name()="AutomationProperties.Name" and contains(., "DualBinding.OverlayAutomationName")]]')) 'The close indicator must not be nested in the binding overlay (issue #228).'
    $confirmingText = @($confirmingNode.SelectNodes('.//*[@*[local-name()="Text" and contains(., "DualBinding.ShutdownConfirmingText")]]')) | Select-Object -First 1
    Assert-Condition ($null -ne $confirmingText) 'The close indicator must show DualBinding.ShutdownConfirmingText (issue #228).'
    Assert-Condition ($confirmingText.GetAttribute('AutomationProperties.LiveSetting') -eq 'Polite') 'The close indicator text must be a polite live region (issue #228).'
    Assert-Condition ([string]::IsNullOrEmpty($confirmingText.GetAttribute('AutomationProperties.Name'))) 'The close indicator text must not carry an AutomationProperties.Name that would replace it for a screen reader (issue #228).'
    Assert-Condition ($confirmingText.GetAttribute('TextWrapping') -eq 'Wrap') 'The close indicator headline must wrap (issue #228).'
    Assert-Condition ($confirmingText.GetAttribute('FontSize') -eq '{StaticResource FontSizeDialogTitle}' -and $confirmingText.GetAttribute('FontWeight') -eq 'Bold') 'The close indicator headline must use the existing dialog title size and Bold, with no new token (issue #228).'
    $confirmingDetail = @($confirmingNode.SelectNodes('.//*[@*[local-name()="Text" and contains(., "DualBinding.ShutdownConfirmingDetailText")]]')) | Select-Object -First 1
    Assert-Condition ($null -ne $confirmingDetail) 'The close indicator must show DualBinding.ShutdownConfirmingDetailText as a second line (issue #228).'
    Assert-Condition ($confirmingDetail.GetAttribute('AutomationProperties.LiveSetting') -eq 'Polite') 'The close indicator second line must be a polite live region (issue #228).'
    Assert-Condition ([string]::IsNullOrEmpty($confirmingDetail.GetAttribute('AutomationProperties.Name'))) 'The close indicator second line must not carry an AutomationProperties.Name (issue #228).'
    Assert-Condition ($confirmingDetail.GetAttribute('TextWrapping') -eq 'Wrap') 'The close indicator second line must wrap (issue #228).'
    Assert-Condition ($confirmingDetail.GetAttribute('Style') -eq '{StaticResource MutedTextStyle}' -and $confirmingDetail.GetAttribute('FontSize') -eq '{StaticResource FontSizeLabel}') 'The close indicator second line must use MutedTextStyle and FontSizeLabel (issue #228).'
    Assert-Condition ($null -eq $confirmingNode.SelectSingleNode('.//*[@*[local-name()="Text" and contains(., "秒")]]')) 'The close indicator must not state a number of seconds (issue #228).'
    # The order of one window-close attempt lives in HardwareDualWindowCloseSequence (issue #239), which the window
    # and OperatorShellTests both run; the order itself is exercised there. This text check only guards what a
    # behaviour test cannot see: that OnClosing still reaches the sequence, supplies each window action exactly
    # once, and does not run the gate or the individual steps itself. It reads OnClosing's body only (up to the
    # next member), not the rest of the file, so a token elsewhere cannot satisfy or break it.
    $mainWindowCode = Get-Content -Raw -LiteralPath (Join-Path $RepositoryRoot 'src/m3/OperatorShell/MainWindow.xaml.cs')
    $closingBegin = $mainWindowCode.IndexOf('private async void OnClosing')
    Assert-Condition ($closingBegin -ge 0 -and $mainWindowCode.IndexOf('private async void OnClosing', $closingBegin + 1) -lt 0) 'MainWindow must declare exactly one OnClosing handler (issue #239).'
    $closingRest = $mainWindowCode.Substring($closingBegin + 1)
    $closingEnd = [regex]::Match($closingRest, '\r?\n    (private|public|internal|protected)\s')
    Assert-Condition $closingEnd.Success 'The member after OnClosing could not be found to bound the scan (issue #239).'
    $closingText = $closingRest.Substring(0, $closingEnd.Index)
    foreach ($closingToken in @('HardwareDualWindowCloseSequence.RunAsync(', 'BeginShutdownConfirmation()', 'EndShutdownConfirmation()', 'CancelBindingOnShutdownAsync()', 'ReportShutdownBlocked(', 'IsEnabled = false', 'IsEnabled = true', '_shutdownStarted = true', '_shutdownStarted = false', '_lifetime.Cancel()', '_dualBindingHostLifetimeMonitor?.Stop()', '_dualBindingHostLifetimeMonitor?.Start()')) {
        $closingTokenCount = ([regex]::Matches($closingText, [regex]::Escape($closingToken))).Count
        Assert-Condition ($closingTokenCount -eq 1) "OnClosing must contain '$closingToken' exactly once; found $closingTokenCount (issues #228, #239)."
    }
    foreach ($closingForbidden in @('HardwareDualWindowShutdownGate', 'TryShutdownAsync')) {
        Assert-Condition (-not $closingText.Contains($closingForbidden)) "OnClosing must not run '$closingForbidden' itself; the close sequence owns it (issue #239)."
    }
    $closeSequenceCode = Get-Content -Raw -LiteralPath (Join-Path $RepositoryRoot 'src/m3/OperatorShell/Hardware/HardwareDualWindowCloseSequence.cs')
    $closeSequenceIndexes = @('steps.StopHostLifetimeMonitor()', 'agent?.BeginConfirmation()', 'steps.DisableWindow()', 'steps.CancelWindowLifetime()', 'HardwareDualWindowShutdownGate.TryShutdownAsync(', 'agent.ReportBlocked(', 'agent.EndConfirmation()', 'agent.EnableWindow()', 'agent.RestartHostLifetimeMonitor()') | ForEach-Object {
        Assert-Condition (([regex]::Matches($closeSequenceCode, [regex]::Escape($_))).Count -eq 1) "HardwareDualWindowCloseSequence must contain '$_' exactly once (issue #239)."
        $closeSequenceCode.IndexOf($_)
    }
    for ($closeSequenceStep = 1; $closeSequenceStep -lt $closeSequenceIndexes.Count; $closeSequenceStep++) {
        Assert-Condition ($closeSequenceIndexes[$closeSequenceStep] -gt $closeSequenceIndexes[$closeSequenceStep - 1]) 'HardwareDualWindowCloseSequence must keep its order: stop monitor, show the indicator, disable the window, cancel the lifetime, run the gate, then report, hide the indicator, re-enable and restart the monitor (issues #228, #239).'
    }

    # 二台のライブ表示（Issue #291）。文言の規則（「同時」「同期」と書かない）と、CAM-A が左・CAM-B が右の固定は
    # markup に書かれているので、ここで固定する。撮影前に閉じる処理が機体照合の再確認と撮影処理への引継ぎより
    # 前にあることも、順序の文字列で固定する（動作は DualLiveStageContracts が見る）。
    $liveStageBegin = $windowText.IndexOf('二台のライブ表示（Issue #291）')
    $liveStageEnd = $windowText.IndexOf('通知はステージ上端に出して')
    Assert-Condition ($liveStageBegin -ge 0 -and $liveStageEnd -gt $liveStageBegin) 'The dual Live stage block was not found in MainWindow.xaml (issue #291).'
    $liveStageText = $windowText.Substring($liveStageBegin, $liveStageEnd - $liveStageBegin)
    foreach ($bannedWord in @('同時', '同期')) {
        Assert-Condition (-not $liveStageText.Contains($bannedWord)) "The dual Live stage must not say '$bannedWord' (issue #291)."
    }
    $paneAIndex = $liveStageText.IndexOf('{Binding PaneA}')
    $paneBIndex = $liveStageText.IndexOf('{Binding PaneB}')
    Assert-Condition ($paneAIndex -ge 0 -and $paneBIndex -gt $paneAIndex) 'CAM-A must be laid out before (left of) CAM-B on the dual Live stage (issue #291).'
    Assert-Condition ($liveStageText.Contains('DualLiveStage') -and $liveStageText.Contains('RefreshBothCommand') -and $liveStageText.Contains('SwitchLiveCommand')) 'The dual Live stage must bind the update-both and switch commands (issue #291).'
    $latchedBegin = $viewModelText.IndexOf('private async Task RunLatchedCaptureAsync')
    Assert-Condition ($latchedBegin -ge 0) 'RunLatchedCaptureAsync was not found in OperatorShellViewModel (issue #291).'
    $prepareIndex = $viewModelText.IndexOf('DualLiveStage.PrepareForCaptureAsync()', $latchedBegin)
    $verifyIndex = $viewModelText.IndexOf('DualBinding.VerifyBindingIsCurrentAsync()', $latchedBegin)
    $activateIndex = $viewModelText.IndexOf('DualBinding.ActivateCaptureAsync(', $latchedBegin)
    Assert-Condition ($prepareIndex -gt $latchedBegin -and $verifyIndex -gt $prepareIndex -and $activateIndex -gt $verifyIndex) 'The bound Live View must be closed and confirmed before the binding is re-verified and capture is activated (issue #291).'

    $fractionConverterPath = Join-Path $RepositoryRoot 'src/m3/OperatorShell/Converters/FractionToMarginConverter.cs'
    Assert-Condition (Test-Path -LiteralPath $fractionConverterPath -PathType Leaf) 'FractionToMarginConverter.cs must exist to position the target reticle and loupe marker overlays.'
    Assert-Condition ((Get-Content -Raw -LiteralPath (Join-Path $RepositoryRoot 'src/m3/OperatorShell/MainWindow.xaml.cs')).Contains('MoveTargetByStageDrag')) 'MainWindow code-behind must wire stage drag input to the target reticle view model method.'

    foreach ($marker in @('AutoFocusCommand', 'CanExecuteAutoFocus', 'IsFocusTargetOutsideLiveCameraDomain', 'IsFocusPanelAvailable', 'DualCameraExecutionEnvironment.HardwareDual', 'MfCoarseForwardCommand', 'MfFineForwardCommand', 'TogglePeakingCommand', 'FocusPeakingOverlayRenderer', 'SwitchLiveCameraToTargetDomainCommand', 'CameraAFocusStatusText', 'FocusExecutionResult', 'LastPreCaptureAutoFocusResult')) {
        Assert-Condition ($viewModelText.Contains($marker)) "Operator shell is missing required focus panel marker (issue #31): $marker"
    }
    foreach ($marker in @('フォーカスパネル AF実行 MFステップ ピーキング 固定状態チップ 撮影系操作', 'MF粗ステップ', 'MF微ステップ', 'フォーカスピーキング')) {
        Assert-Condition ($windowText.Contains($marker)) "Operator shell window is missing required focus panel binding/marker (issue #31): $marker"
    }
    $peakingRendererPath = Join-Path $RepositoryRoot 'src/m3/OperatorShell/Simulated/FocusPeakingOverlayRenderer.cs'
    Assert-Condition (Test-Path -LiteralPath $peakingRendererPath -PathType Leaf) 'FocusPeakingOverlayRenderer.cs must exist to render the preview-only focus peaking overlay (issue #31).'

    foreach ($marker in @('CaptureWithAutoFocusCommand', 'CanCaptureWithAutoFocus', 'RunCaptureWithAutoFocusAsync', 'SimulatePreCaptureAutoFocus', 'IsActionZonePreparing', 'IsActionZoneProcessing', 'IsActionZoneReview', 'ProgressWatchdogText', 'RecordPreCaptureAutoFocusOutcome')) {
        Assert-Condition ($viewModelText.Contains($marker)) "Operator shell is missing required action zone / 撮影+AF marker (issue #33): $marker"
    }
    foreach ($marker in @('アクションゾーン 状態駆動 設置判定撮影 自動進捗 結果', '従ボタン 撮影 + AF', 'A→Bの順に撮影し、完了後に合成へ進みます', 'アクションゾーン state1 準備中 設置判定と撮影ボタン', 'アクションゾーン state2 自動進捗ストリップ', 'アクションゾーン state3 結果パネル')) {
        Assert-Condition ($windowText.Contains($marker)) "Operator shell window is missing required action zone binding/marker (issue #33): $marker"
    }
    Assert-Condition (-not $windowText.Contains('アクションゾーン 撮影と結果 暫定配置')) 'Issue #33 must replace the provisional single-block アクションゾーン layout with the state-driven 3-way one.'

    foreach ($marker in @('DocumentTiltDetector', 'TiltRollDegrees', 'TiltRollDegreesText', 'CurrentLiveTiltSourceImage', 'TiltToleranceDegrees', 'TiltToleranceInputText', 'TiltToleranceChipText', 'IsGridOverlayEnabled', 'IsTombOverlayEnabled', 'IsOverlapBandOverlayEnabled', 'IsSafeMarginOverlayEnabled', 'IsOverlapBandVisible', '許容値未設定', '検出不能')) {
        Assert-Condition ($viewModelText.Contains($marker)) "Operator shell is missing required alignment guide / tilt reading marker (issue #32): $marker"
    }
    $tiltDetectorPath = Join-Path $RepositoryRoot 'src/m3/OperatorShell/Simulated/DocumentTiltDetector.cs'
    Assert-Condition (Test-Path -LiteralPath $tiltDetectorPath -PathType Leaf) 'DocumentTiltDetector.cs must exist to compute the preview-only ROLL tilt reading (issue #32).'
    Assert-Condition (-not (Get-Content -Raw -LiteralPath $tiltDetectorPath).Contains('CanCapture')) 'DocumentTiltDetector must stay a pure detection function with no reference back into capture/readiness state.'
    foreach ($marker in @('設置ガイドオーバーレイ', '方眼グリッド', 'トンボ', '安全マージン', 'SAFE MARGIN', '傾き読み値 常駐行', '許容範囲チップ')) {
        Assert-Condition ($windowText.Contains($marker)) "Operator shell window is missing required alignment guide / tilt reading binding/marker (issue #32): $marker"
    }

    # issue #34: menu bar replaces the left-nav TabControl. ファイル/カメラ/表示/ツール/ヘルプの
    # 5メニューのみで構成し、左ナビ（TabStripPlacement="Left"）は削除され、編集メニューは
    # 設置しない（原本の無加工・byte-identical保存契約のため画像編集機能が設計上存在しない）。
    Assert-Condition ($windowText.Contains('<Menu ')) 'Operator shell window must add a WPF Menu element for the menu bar (issue #34).'
    Assert-Condition (-not $windowText.Contains('TabStripPlacement="Left"')) 'Issue #34 must remove the left-nav TabControl (TabStripPlacement="Left").'
    Assert-Condition (-not $windowText.Contains('Header="編集')) 'Issue #34 must not add an 編集 (Edit) top-level menu — no image-editing feature exists in this contract.'
    foreach ($marker in @('メニューバー ファイル カメラ 表示 ツール ヘルプ', 'ファイル(_F)', 'カメラ(_C)', '表示(_V)', 'ツール(_T)', 'ヘルプ(_H)', '保存先を指定', 'このPCのフォルダへ保存(_E)', '終了(_X)', '運用構成(_M)', 'カメラ設定を表示（read-only）', 'readiness再検査(_R)', '拡大エリア倍率', '傾き読み値の表示', '設置・校正(_S)', '再合成（別job）(_R)', '保存・診断(_D)', '技術情報（error code・ログ位置）(_T)', 'バージョン(_V)', '撮影ダッシュボードへ戻る 保守画面から戻る')) {
        Assert-Condition (($windowText + $viewModelText).Contains($marker)) "Operator shell is missing required menu bar binding/marker (issue #34): $marker"
    }
    foreach ($marker in @('SelectedPage', 'PageTitle', 'ShowDashboardCommand', 'ShowSetupCommand', 'ShowCameraSettingsCommand', 'ShowDiagnosticsCommand', 'IsSingleCameraModeChecked', 'IsDualCameraModeChecked', 'IsLoupeZoom100Checked', 'IsLoupeZoom200Checked', 'IsTiltReadingVisible', 'DualCameraIdentityStatusText', 'AppVersionText')) {
        Assert-Condition ($viewModelText.Contains($marker)) "Operator shell is missing required menu bar view model marker (issue #34): $marker"
    }
    $stringEqualsVisibilityConverterPath = Join-Path $RepositoryRoot 'src/m3/OperatorShell/Converters/StringEqualsVisibilityConverter.cs'
    Assert-Condition (Test-Path -LiteralPath $stringEqualsVisibilityConverterPath -PathType Leaf) 'StringEqualsVisibilityConverter.cs must exist to switch between the dashboard and maintenance pages without a TabControl (issue #34).'

    [xml]$hardwareWindowXml = Get-Content -Raw -LiteralPath $hardwareWindowPath
    $hardwareWindowText = Get-Content -Raw -LiteralPath $hardwareWindowPath
    $hardwareViewModelText = Get-Content -Raw -LiteralPath $hardwareViewModelPath
    $dualCompositionText = Get-Content -Raw -LiteralPath $dualCompositionPath
    Assert-Condition ($hardwareWindowXml.Window.Title.Contains('HARDWARE') -and $hardwareWindowXml.Window.Title.Contains('一台構成')) 'Hardware window title must identify the real SingleCamera boundary.'
    foreach ($marker in @('SingleCamera', '接続台数から推定・自動降格しません', '継続Live View', '未確定transactionの結果を確認', 'byte-identical', '再合成（SingleCameraでは対象外）')) {
        Assert-Condition (($hardwareWindowText + $hardwareViewModelText).Contains($marker)) "Hardware SingleCamera shell is missing required marker: $marker"
    }
    Assert-Condition ($hardwareViewModelText.Contains('IHardwareSingleCameraOperations')) 'Hardware SingleCamera shell must use the typed Camera Agent facade.'
    Assert-Condition ($hardwareViewModelText.Contains('SavePendingAsync')) 'Hardware capture must durably reserve its client transaction ID before dispatch.'
    Assert-Condition ($hardwareViewModelText.Contains('GetTransactionResultAsync')) 'Hardware recovery must query the existing transaction without recapture.'
    Assert-Condition (-not $hardwareViewModelText.Contains('DllImport')) 'Hardware shell must not invoke native camera APIs in-process.'
    # Window-close indicator of the SingleCamera window (issue #244). The window is disabled while the Camera Agent's
    # end is awaited, so the texts must be announced live regions (no fixed AutomationProperties.Name, which would
    # replace the text for a screen reader), shown through IsShutdownConfirming, and raised before the window is disabled.
    Assert-Condition ($hardwareWindowText.Contains('IsShutdownConfirming')) 'The SingleCamera window must show its close indicator through IsShutdownConfirming (issue #244).'
    foreach ($shutdownTextBinding in @('ShutdownConfirmingText', 'ShutdownConfirmingDetailText', 'ShutdownFrameWaitText')) {
        $shutdownTextNode = @($hardwareWindowXml.SelectNodes(('//*[@*[local-name()="Text" and .="{{Binding {0}}}"]]' -f $shutdownTextBinding))) | Select-Object -First 1
        Assert-Condition ($null -ne $shutdownTextNode) "The SingleCamera window must show $shutdownTextBinding (issue #244)."
        Assert-Condition ($shutdownTextNode.GetAttribute('AutomationProperties.LiveSetting') -eq 'Polite' -and $shutdownTextNode.GetAttribute('controls:LiveRegion.Announce') -eq 'True') "$shutdownTextBinding must be a polite announced live region (issue #244)."
        Assert-Condition ([string]::IsNullOrEmpty($shutdownTextNode.GetAttribute('AutomationProperties.Name'))) "$shutdownTextBinding must not carry a fixed AutomationProperties.Name (issue #244)."
        Assert-Condition ($shutdownTextNode.GetAttribute('TextWrapping') -eq 'Wrap') "$shutdownTextBinding must wrap (issue #244)."
    }
    $hardwareWindowCode = Get-Content -Raw -LiteralPath (Join-Path $RepositoryRoot 'src/m3/OperatorShell/HardwareSingleCameraWindow.xaml.cs')
    $hardwareClosingBegin = $hardwareWindowCode.IndexOf('private async void OnClosing')
    Assert-Condition ($hardwareClosingBegin -ge 0) 'The SingleCamera window must keep its OnClosing handler (issue #244).'
    # Bound the scan to OnClosing's own body (up to the next member, as for MainWindow); OnClosing is the last member
    # today, in which case the rest of the file is its body.
    $hardwareClosingRest = $hardwareWindowCode.Substring($hardwareClosingBegin + 1)
    $hardwareClosingEnd = [regex]::Match($hardwareClosingRest, '\r?\n    (private|public|internal|protected)\s')
    $hardwareClosingText = if ($hardwareClosingEnd.Success) { $hardwareClosingRest.Substring(0, $hardwareClosingEnd.Index) } else { $hardwareClosingRest }
    $hardwareBeginIndex = $hardwareClosingText.IndexOf('BeginShutdownConfirmation()')
    Assert-Condition ($hardwareBeginIndex -ge 0 -and ([regex]::Matches($hardwareClosingText, [regex]::Escape('BeginShutdownConfirmation()'))).Count -eq 1) 'The SingleCamera OnClosing must raise the close indicator exactly once (issue #244).'
    Assert-Condition ($hardwareBeginIndex -lt $hardwareClosingText.IndexOf('IsEnabled = false;')) 'The SingleCamera OnClosing must raise the close indicator before it disables the window (issue #244).'
    Assert-Condition ($hardwareBeginIndex -lt $hardwareClosingText.IndexOf('ShutdownAsync()')) 'The SingleCamera OnClosing must raise the close indicator before it waits for ShutdownAsync (issue #244).'

    foreach ($marker in @('CAM-A原画像の確認', 'CAM-B原画像の確認', 'このPCのフォルダへ保存', '実JPEG合成完了', 'DualCameraExecutionEnvironment.TestSynthetic')) {
        Assert-Condition (($windowText + $viewModelText + $dualCompositionText).Contains($marker)) "Formal DualCamera WPF flow is missing required marker: $marker"
    }
    Assert-Condition ($dualCompositionText.Contains('DualCameraProductFlow')) 'WPF composition must use the typed DualCamera application flow.'
    Assert-Condition ($dualCompositionText.Contains('M2OfflineStitcherProcessAdapter')) 'WPF composition must connect the M2 offline stitcher adapter.'
    Assert-Condition ($dualCompositionText.Contains('does not fall back to SingleCamera')) 'Missing M2 adapter must fail closed without SingleCamera fallback.'
    foreach ($marker in @('DualCameraExecutionEnvironment.HardwareDual', 'HardwareDualCaptureSource', 'DualCameraIdentitySnapshot.HardwarePending')) {
        Assert-Condition ($dualCompositionText.Contains($marker)) "HardwareDual production composition is missing fail-closed marker: $marker"
    }

    # Issue #238: AutomationProperties.LiveSetting only declares a live region; WPF does not raise LiveRegionChanged
    # when its text changes. Every live region must therefore opt in to the LiveRegion.Announce attached property
    # (which raises the event from the peer), and Announce is only meaningful on a region that has a LiveSetting.
    $liveRegionSourcePath = Join-Path $RepositoryRoot 'src/m3/OperatorShell/Controls/LiveRegion.cs'
    Assert-Condition (Test-Path -LiteralPath $liveRegionSourcePath -PathType Leaf) 'LiveRegion.cs must exist to raise LiveRegionChanged for live regions (issue #238).'
    $liveRegionSourceText = Get-Content -Raw -LiteralPath $liveRegionSourcePath
    Assert-Condition ($liveRegionSourceText.Contains('RaiseAutomationEvent(AutomationEvents.LiveRegionChanged)')) 'LiveRegion must raise AutomationEvents.LiveRegionChanged from the peer (issue #238).'
    foreach ($liveRegionWindow in @(
            @{ Name = 'MainWindow.xaml'; Xml = $windowXml; MinimumCount = 20 },
            @{ Name = 'HardwareSingleCameraWindow.xaml'; Xml = $hardwareWindowXml; MinimumCount = 4 })) {
        $liveRegionXml = $liveRegionWindow.Xml
        Assert-Condition ($liveRegionXml.DocumentElement.GetAttribute('xmlns:controls') -eq 'clr-namespace:A0CameraStitcher.M3.OperatorShell.Controls') "$($liveRegionWindow.Name) must map the controls prefix to the LiveRegion namespace (issue #238)."
        $liveNodes = @($liveRegionXml.SelectNodes('//*[@*[local-name()="AutomationProperties.LiveSetting"]]'))
        # MinimumCount counts the regions that announce (LiveSetting other than Off). Elements that change every
        # second or duplicate a persistent region are deliberately Off and are not counted (issue #238).
        $announcingLiveNodes = @($liveNodes | Where-Object { $_.GetAttribute('AutomationProperties.LiveSetting') -ne 'Off' })
        Assert-Condition ($announcingLiveNodes.Count -ge $liveRegionWindow.MinimumCount) "$($liveRegionWindow.Name) has $($announcingLiveNodes.Count) announcing LiveSetting elements, expected at least $($liveRegionWindow.MinimumCount) (issue #238)."
        foreach ($liveNode in $liveNodes) {
            $liveSetting = $liveNode.GetAttribute('AutomationProperties.LiveSetting')
            if ($liveSetting -eq 'Off') {
                Assert-Condition ([string]::IsNullOrEmpty($liveNode.GetAttribute('controls:LiveRegion.Announce'))) "$($liveRegionWindow.Name) <$($liveNode.LocalName)> has LiveSetting=Off together with LiveRegion.Announce; remove Announce (issue #238)."
                continue
            }
            $liveBinding = @($liveNode.Attributes | Where-Object { $_.Name -eq 'Text' }) | Select-Object -First 1
            $liveDescription = "$($liveRegionWindow.Name) <$($liveNode.LocalName) Text=$($liveBinding.Value)>"
            Assert-Condition ($liveNode.LocalName -eq 'TextBlock') "$liveDescription has LiveSetting but is not a TextBlock, which LiveRegion.Announce cannot observe (issue #238)."
            Assert-Condition ($liveNode.GetAttribute('controls:LiveRegion.Announce') -eq 'True') "$liveDescription has LiveSetting=$liveSetting without controls:LiveRegion.Announce=""True"", so a text change is not announced (issue #238)."
        }
        $announceNodes = @($liveRegionXml.SelectNodes('//*[@*[local-name()="LiveRegion.Announce"]]'))
        foreach ($announceNode in $announceNodes) {
            Assert-Condition (-not [string]::IsNullOrEmpty($announceNode.GetAttribute('AutomationProperties.LiveSetting'))) "$($liveRegionWindow.Name) has LiveRegion.Announce on an element without AutomationProperties.LiveSetting (issue #238)."
            # WPF returns a fixed AutomationProperties.Name in preference to the Text, so a fixed Name on a live region
            # makes the screen reader read the label instead of the changed text. Only a Name bound to the text is allowed.
            $announceName = $announceNode.GetAttribute('AutomationProperties.Name')
            Assert-Condition ([string]::IsNullOrEmpty($announceName) -or $announceName.StartsWith('{Binding')) "$($liveRegionWindow.Name) <$($announceNode.LocalName) Text=$($announceNode.GetAttribute('Text'))> has a fixed AutomationProperties.Name ""$announceName"" on a LiveRegion.Announce element; delete it or bind it to the text (issue #238)."
        }
    }
    # Issue #242: the main capture button is shown only while the action zone is in its preparing state. During a run
    # the progress strip replaces it, which is why the re-check wording cannot flash on it when the stored ID is set mid-run.
    $wpdCaptureButtons = @($windowXml.SelectNodes("//*[local-name()='Button'][@Command='{Binding CaptureCommand}'][ancestor::*[@Content='{Binding WpdCaptureStage}']]"))
    Assert-Condition ($wpdCaptureButtons.Count -eq 1) 'MainWindow.xaml must have exactly one capture button in the WPD capture route (issue #351).'
    $wpdCaptureButton = $wpdCaptureButtons[0]
    Assert-Condition ($wpdCaptureButton.GetAttribute('AutomationProperties.AutomationId') -eq 'WpdCapturePair' -and
        $wpdCaptureButton.SelectSingleNode("ancestor::*[starts-with(@Visibility, '{Binding IsPreparationVisible,')]") -ne $null) 'The WPD capture button must sit in the preparation panel (issue #351).'
    foreach ($commandName in @('CaptureCommand', 'CaptureWithAutoFocusCommand')) {
        $captureButtons = @($windowXml.SelectNodes("//*[local-name()='Button'][@Command='{Binding $commandName}']") |
            Where-Object { -not [object]::ReferenceEquals($_, $wpdCaptureButton) })
        Assert-Condition ($captureButtons.Count -eq 1) "MainWindow.xaml must have exactly one button bound to $commandName outside the WPD capture route, found $($captureButtons.Count) (issue #242)."
        $ancestor = $captureButtons[0].ParentNode
        $underPreparingZone = $false
        while ($null -ne $ancestor -and $ancestor.NodeType -eq 'Element') {
            if ($ancestor.GetAttribute('Visibility') -like '*IsActionZonePreparing*') { $underPreparingZone = $true; break }
            $ancestor = $ancestor.ParentNode
        }
        Assert-Condition $underPreparingZone "The button bound to $commandName must sit under the element whose Visibility is bound to IsActionZonePreparing (issue #242)."
    }
    # Issue #242: in the result panel the re-stitch button and the prepare-new-capture button used to sit in the
    # same Grid cell, so one covered the other. They must occupy different cells, and the re-stitch button is only
    # shown on the ordinary two-camera path.
    $restitchButtons = @($windowXml.SelectNodes('//*[local-name()="Button"][@Command="{Binding RestitchCommand}"]'))
    Assert-Condition ($restitchButtons.Count -eq 1) "MainWindow.xaml must have exactly one re-stitch button, found $($restitchButtons.Count) (issue #242)."
    $restitchButton = $restitchButtons[0]
    Assert-Condition ($restitchButton.GetAttribute('Visibility') -like '*IsRestitchButtonVisible*') 'The re-stitch button must bind its Visibility to IsRestitchButtonVisible so that it is hidden where it can never apply (issue #242).'
    # A cell range covers Grid.Row..Row+RowSpan-1 and Grid.Column..Column+ColumnSpan-1, so a button that spans into
    # another button's cell is caught as well. Missing attributes mean row 0, column 0, span 1.
    $gridCellsOf = {
        param($node)
        $intAttribute = {
            param($name, $default)
            $text = $node.GetAttribute($name)
            if ([string]::IsNullOrEmpty($text)) { $default } else { [int]$text }
        }
        $row = & $intAttribute 'Grid.Row' 0
        $column = & $intAttribute 'Grid.Column' 0
        $rowSpan = & $intAttribute 'Grid.RowSpan' 1
        $columnSpan = & $intAttribute 'Grid.ColumnSpan' 1
        foreach ($cellRow in $row..($row + $rowSpan - 1)) {
            foreach ($cellColumn in $column..($column + $columnSpan - 1)) { "$cellRow,$cellColumn" }
        }
    }
    Assert-Condition ([string]::IsNullOrEmpty($restitchButton.GetAttribute('Grid.ColumnSpan'))) 'The re-stitch button must stay within its own column; spanning the row makes it wider than the buttons above it (issue #242).'
    $restitchCells = @(& $gridCellsOf $restitchButton)
    $siblingButtons = @($restitchButton.ParentNode.ChildNodes | Where-Object { $_.NodeType -eq 'Element' -and $_.LocalName -eq 'Button' -and -not [object]::ReferenceEquals($_, $restitchButton) })
    Assert-Condition ($siblingButtons.Count -ge 2) 'The re-stitch button must share its Grid with the prepare-new-capture and accept buttons (issue #242).'
    foreach ($siblingButton in $siblingButtons) {
        $sharedCells = @(& $gridCellsOf $siblingButton | Where-Object { $restitchCells -contains $_ })
        Assert-Condition ($sharedCells.Count -eq 0) "Button '$($siblingButton.GetAttribute('Content'))' covers Grid cell ($($sharedCells -join '; ')) of the re-stitch button; one covers the other (issue #242)."
    }
    # Issues #229 and #242 review: the accessible name of these two buttons starts with the visible label
    # (WCAG 2.5.3, label in name) and is Japanese. The result panel's accept button follows its label, which
    # changes with the mode, so its name is bound to the view model instead of being fixed.
    $acceptReviewButtons = @($windowXml.SelectNodes('//*[local-name()="Button"][@Command="{Binding AcceptReviewCommand}"]'))
    Assert-Condition ($acceptReviewButtons.Count -eq 1) "MainWindow.xaml must have exactly one button bound to AcceptReviewCommand, found $($acceptReviewButtons.Count) (issue #242)."
    Assert-Condition ($acceptReviewButtons[0].GetAttribute('Content') -eq '{Binding ReviewPrimaryActionText}' -and $acceptReviewButtons[0].GetAttribute('AutomationProperties.Name') -eq '{Binding ReviewPrimaryActionAutomationName}') 'The accept button must bind its accessible name to ReviewPrimaryActionAutomationName so that it starts with the changing label (issue #242).'
    Assert-Condition (-not $windowText.Contains('固定ローカルへ保持')) 'MainWindow.xaml must call the app''s own store 保管, not 固定ローカルへ保持 (issue #242).'
    $singleExportButtons = @($hardwareWindowXml.SelectNodes('//*[local-name()="Button"][@Command="{Binding ExportCommand}"]'))
    Assert-Condition ($singleExportButtons.Count -eq 1) "HardwareSingleCameraWindow.xaml must have exactly one button bound to ExportCommand, found $($singleExportButtons.Count) (issue #229)."
    $singleExportLabel = $singleExportButtons[0].GetAttribute('Content')
    $singleExportName = $singleExportButtons[0].GetAttribute('AutomationProperties.Name')
    Assert-Condition ($singleExportName.StartsWith($singleExportLabel)) "The single export button's accessible name '$singleExportName' must start with its label '$singleExportLabel' (issue #229)."
    Assert-Condition (-not ($singleExportName -match '[A-Za-z]{3,}')) "The single export button's accessible name '$singleExportName' must not carry English words (issue #229)."
    # Issue #249 (WCAG 2.5.3 Label in Name): the accessible name of a control must contain the text it shows, or voice
    # control by that text does not reach it. A fixed AutomationProperties.Name is compared with the fixed label
    # (Content / Header / nested Text) after dropping what is not spoken: the access key marker "(_X)" or "_", a
    # trailing ellipsis, and leading symbol glyphs. A control whose label is bound must bind its name too; the view
    # model tests (AssertAccessibleNamesContainVisibleLabels in OperatorShellTests) check those state by state. A
    # static text with a fixed Text must not hide it behind a different fixed name either.
    $normalizeLabel = {
        param([string]$text)
        $label = [regex]::Replace($text, '\(_.\)', '')
        $label = $label.Replace('_', '')
        $label = [regex]::Replace($label, '(\.\.\.|…)\s*$', '')
        $label = [regex]::Replace($label, '^[^\p{L}\p{N}]+', '')
        $label.Trim()
    }
    $labelledControlNames = @('Button', 'CheckBox', 'RadioButton', 'ToggleButton', 'MenuItem')
    # A TextBlock whose Text is bound and whose AutomationProperties.Name is fixed shows a value that the fixed name
    # hides from a screen reader and from voice control. Issue #263 owns these 24 existing cases and removes them
    # one by one; this list only stops a new one from being added. Each entry is "file | Text binding | fixed name".
    # Delete an entry when #263 fixes it, and do not add one.
    $boundTextFixedNameAllowList = @(
        'MainWindow.xaml | {Binding SelectedOperatingMode} | 状態チップ 現在の運用構成モード',
        'MainWindow.xaml | {Binding ProfileText} | 設置プロファイル 版と期限',
        'MainWindow.xaml | {Binding CameraAStatus} | CAM-A 状態表示',
        'MainWindow.xaml | {Binding CameraBStatus} | CAM-B 状態表示',
        'MainWindow.xaml | {Binding ReviewStatusText} | 撮影レビューの復元状態 未確認件数と採用済み件数',
        'MainWindow.xaml | {Binding StageReviewBadgeText} | ステージ表示 結果確認バッジ',
        'MainWindow.xaml | {Binding StageCompositeOverlapBandText} | 重複帯 幅pxプレースホルダ値 実測未接続',
        'MainWindow.xaml | {Binding StageCompositeFreshnessText} | 非ライブ側 鮮度バッジ 経過秒',
        'MainWindow.xaml | {Binding LoupePlaceholderText} | 拡大エリア フレーム未取得プレースホルダ',
        'MainWindow.xaml | {Binding LoupeSourceLabelText} | 拡大エリア 表示ソースカメラ',
        'MainWindow.xaml | {Binding LoupeFreshnessText} | 拡大エリア 鮮度バッジ 非ライブ側静止画',
        'MainWindow.xaml | {Binding ProgressWatchdogText} | watchdog残り秒 実データ未接続時は180秒契約の静的表示',
        'MainWindow.xaml | {Binding TiltRollDegreesText} | 傾き読み値 面内回転ROLL角 検出不能時は数値を出さない',
        'MainWindow.xaml | {Binding TechnicalDetail} | 詳細情報 error code ログ位置',
        'MainWindow.xaml | {Binding FocusPositionText} | フォーカス状態値 read-only 相対インジケータ 絶対値スライダーではない',
        'MainWindow.xaml | {Binding CameraBFocusStatusText} | CAM-B フォーカス固定状態チップ',
        'MainWindow.xaml | {Binding CameraAFocusStatusText} | CAM-A フォーカス固定状態チップ',
        'MainWindow.xaml | {Binding PhysicalAdjustmentText} | 必要な物理調整',
        'MainWindow.xaml | {Binding DualBinding.HeadlineKind} | 機体照合の状態区分',
        'MainWindow.xaml | {Binding DualBinding.ResidualRiskText, Mode=OneTime} | 機体照合の残留リスク',
        'MainWindow.xaml | {Binding DualBinding.PreviewPlaceholderText} | ライブ表示の代替説明',
        'MainWindow.xaml | {Binding DualBinding.SelectedCandidateName, StringFormat=表示中: {0}} | 表示中の候補',
        'HardwareSingleCameraWindow.xaml | {Binding ObservedSettingsText} | read-only observed camera settings',
        'HardwareSingleCameraWindow.xaml | {Binding HistoricalReviewPageText} | 未確認の保存結果のページ'
    )
    $boundTextFixedNameFound = New-Object System.Collections.Generic.List[string]
    $labelInNameFailures = New-Object System.Collections.Generic.List[string]
    $labelInNameChecked = 0
    foreach ($labelFile in @('MainWindow.xaml', 'HardwareSingleCameraWindow.xaml', 'LaunchWindow.xaml', 'ReviewImageWindow.xaml', 'HistoricalReviewWindow.xaml')) {
        [xml]$labelXml = Get-Content -Raw -LiteralPath (Join-Path $RepositoryRoot "src/m3/OperatorShell/$labelFile")
        foreach ($labelNode in @($labelXml.SelectNodes('//*[@*[local-name()="AutomationProperties.Name"]]'))) {
            $accessibleName = $labelNode.GetAttribute('AutomationProperties.Name')
            $isControl = $labelledControlNames -contains $labelNode.LocalName
            $visibleTexts = @()
            foreach ($attributeName in @('Content', 'Header', 'Text')) {
                if ($labelNode.HasAttribute($attributeName)) { $visibleTexts += $labelNode.GetAttribute($attributeName) }
            }
            if ($isControl -and $labelNode.LocalName -ne 'MenuItem') {
                foreach ($nested in @($labelNode.SelectNodes('.//*[@Text or @Content]'))) {
                    foreach ($attributeName in @('Content', 'Text')) {
                        if ($nested.HasAttribute($attributeName)) { $visibleTexts += $nested.GetAttribute($attributeName) }
                    }
                }
            }
            if ($visibleTexts.Count -eq 0 -or (-not $isControl -and -not $labelNode.HasAttribute('Text'))) { continue }
            $where = "$labelFile <$($labelNode.LocalName)> name='$accessibleName'"
            if ($accessibleName.Contains('{')) { continue }
            foreach ($visibleText in $visibleTexts) {
                if ($visibleText.Contains('{')) {
                    if ($isControl) { $labelInNameFailures.Add("$where has a fixed name but a bound label '$visibleText'; bind the name to the view model so that it follows the label.") }
                    elseif ($labelNode.LocalName -eq 'TextBlock') { $boundTextFixedNameFound.Add("$labelFile | $visibleText | $accessibleName") }
                    continue
                }
                $label = & $normalizeLabel $visibleText
                if ($label.Length -eq 0) { continue }
                $labelInNameChecked++
                if (-not $accessibleName.Contains($label)) { $labelInNameFailures.Add("$where does not contain its visible label '$label'.") }
            }
        }
    }
    Assert-Condition ($labelInNameFailures.Count -eq 0) ("Accessible names must contain the visible label (WCAG 2.5.3, issue #249):$([Environment]::NewLine)" + ($labelInNameFailures -join [Environment]::NewLine))
    Assert-Condition ($labelInNameChecked -ge 40) "The label-in-name check compared only $labelInNameChecked labels; it must keep reaching the windows' controls (issue #249)."
    $newBoundTextFixedName = @($boundTextFixedNameFound | Where-Object { $boundTextFixedNameAllowList -notcontains $_ })
    Assert-Condition ($newBoundTextFixedName.Count -eq 0) ("A TextBlock with a bound Text must not get a fixed AutomationProperties.Name, which hides the value it shows (issue #263; do not extend the allow list):$([Environment]::NewLine)" + ($newBoundTextFixedName -join [Environment]::NewLine))
    Assert-Condition ($boundTextFixedNameFound.Count -ge 20) "The bound-text check found only $($boundTextFixedNameFound.Count) TextBlocks; it must keep reaching them (issue #263)."
    $fixedBoundTextEntries = @($boundTextFixedNameAllowList | Where-Object { $boundTextFixedNameFound -notcontains $_ })
    if ($fixedBoundTextEntries.Count -gt 0) {
        Write-Host ("Note: {0} allow list entries no longer match a TextBlock; delete them from `$boundTextFixedNameAllowList (issue #263):{1}{2}" -f $fixedBoundTextEntries.Count, [Environment]::NewLine, ($fixedBoundTextEntries -join [Environment]::NewLine))
    }
    Assert-Condition ($windowText.Contains('AutomationProperties.Name="{Binding CaptureWithAutoFocusUnavailableReason, StringFormat=') -and -not $windowText.Contains('撮影+AF 実機モードでは実行不可 理由')) 'The 撮影+AF reason row must bind its accessible name to its text instead of replacing it with a fixed name (issue #249).'
    # Long reasons and status sentences must wrap instead of being cut off (issue #249).
    foreach ($wrappedBinding in @('CaptureDisabledReason', 'StatusMessage', 'BlockerText', 'CautionText', 'InfoText', 'CaptureWithAutoFocusUnavailableReason')) {
        $wrappedNodes = @($windowXml.SelectNodes(('//*[local-name()="TextBlock"][@Text="{{Binding {0}}}"]' -f $wrappedBinding)))
        Assert-Condition ($wrappedNodes.Count -ge 1) "MainWindow.xaml has no TextBlock showing $wrappedBinding (issue #249)."
        $unwrappedNodes = @($wrappedNodes | Where-Object { $_.GetAttribute('TextWrapping') -ne 'Wrap' })
        Assert-Condition ($unwrappedNodes.Count -eq 0) "Every TextBlock showing $wrappedBinding must set TextWrapping=Wrap so that a long sentence is not cut off; $($unwrappedNodes.Count) of $($wrappedNodes.Count) do not (issue #249)."
    }
    # Issue #351: the placeholders for the joined-video work must have nothing to press into.
    # The child view model takes no constructor argument and holds nothing that reaches a device, pipe, process or file;
    # every element added for them (x:Name starting with IntegrationSlot_) has no Command and no Click, and each button
    # is enabled only through the one availability decision. The reasons they show live in OperatorIntegrationSlots only.
    $slotViewModelPath = Join-Path $RepositoryRoot 'src/m3/OperatorShell/ViewModels/LiveCompositeControlsViewModel.cs'
    $slotViewModelText = Get-Content -Raw -LiteralPath $slotViewModelPath
    foreach ($forbiddenToken in @('Agent', 'Pipe', 'Process', 'DllImport', 'LibraryImport', 'ComImport', 'File.', 'ICommand', 'RelayCommand', 'System.Windows.Input')) {
        Assert-Condition (-not $slotViewModelText.Contains($forbiddenToken)) "LiveCompositeControlsViewModel must not contain '$forbiddenToken': a press on a placeholder must have nowhere to go (issue #351)."
    }
    Assert-Condition ($slotViewModelText.Contains('public LiveCompositeControlsViewModel()') -and $viewModelText.Contains('LiveCompositeControlsViewModel LiveCompositeControls { get; } = new();')) 'LiveCompositeControlsViewModel must be created with no argument (issue #351).'
    $slotNodes = @($windowXml.SelectNodes('//*[@*[local-name()="Name" and starts-with(., "IntegrationSlot_")]]'))
    Assert-Condition ($slotNodes.Count -ge 15) "MainWindow.xaml must keep the integration slot placeholders; found only $($slotNodes.Count) elements named IntegrationSlot_* (issue #351)."
    foreach ($slotNode in $slotNodes) {
        foreach ($slotElement in @($slotNode.SelectNodes('descendant-or-self::*'))) {
            Assert-Condition ($slotElement.LocalName -notmatch '(^|\.)(InputBindings|KeyBinding|MouseBinding|EventSetter|EventTrigger|Behaviors)$') "The integration slot element <$($slotElement.LocalName)> must not carry an input binding, event setter or behavior: a press on a placeholder must have nowhere to go (issue #351)."
            foreach ($slotAttribute in @($slotElement.Attributes)) {
                Assert-Condition (@('Command', 'CommandParameter', 'Click', 'MouseDown', 'PreviewMouseDown', 'MouseLeftButtonDown', 'MouseLeftButtonUp', 'Checked', 'Unchecked') -notcontains $slotAttribute.LocalName) "The integration slot element <$($slotElement.LocalName)> must not set $($slotAttribute.LocalName): a press on a placeholder must have nowhere to go (issue #351)."
            }
            if ($slotElement.LocalName -eq 'Button') {
                $slotEnabled = $slotElement.GetAttribute('IsEnabled')
                Assert-Condition ($slotEnabled.StartsWith('{Binding LiveCompositeControls.Can')) "An integration slot button must be enabled only through its availability decision (issue #351)."
            }
        }
    }
    $slotBlockedWords = @('自動で位置を合わせる機能', '位置を手で直す機能', '校正の機能は、まだ入っていません', '水準器は、まだ入っていません', 'ライブで合成を見る機能は、まだ入っていません', '左右のカメラの設定の違いを調べる機能')
    foreach ($blockedWord in $slotBlockedWords) {
        Assert-Condition (-not ($windowText + $viewModelText + $slotViewModelText).Contains($blockedWord)) "The reason '$blockedWord' must live only in OperatorIntegrationSlots (issue #351)."
    }
    foreach ($keptSentence in @('校正を始める', 'PITCHは対象外', '常時禁止:', '予定する自動補正')) {
        Assert-Condition ($windowText.Contains($keptSentence)) "Adding the placeholders must not change the existing sentence '$keptSentence' (issue #351)."
    }
    # Issue #351: the live stage of the WPD route. Nothing here is built unless the route is chosen, and a press
    # has one way out: the one button. The whole operator shell is checked: no native or COM import in any source,
    # no input binding, event setter or behavior in any markup. The stage's own markup (x:Name starting with WpdLiveStage_)
    # carries no click or mouse handler and exactly one command, the primary button's.
    $appStartupTextEarly = Get-Content -Raw -LiteralPath (Join-Path $RepositoryRoot 'src/m3/OperatorShell/App.xaml.cs')
    $shellRoot = Join-Path $RepositoryRoot 'src/m3/OperatorShell'
    foreach ($shellSource in @(Get-ChildItem -LiteralPath $shellRoot -Recurse -Filter '*.cs' | Where-Object { $_.FullName -notmatch '[\\/](obj|bin)[\\/]' })) {
        $shellSourceText = Get-Content -Raw -LiteralPath $shellSource.FullName
        Assert-Condition ($shellSourceText -notmatch 'LibraryImport|ComImport') "$($shellSource.Name) must not declare a native import or a COM import (issue #351)."
    }
    foreach ($shellMarkup in @(Get-ChildItem -LiteralPath $shellRoot -Recurse -Filter '*.xaml' | Where-Object { $_.FullName -notmatch '[\\/](obj|bin)[\\/]' })) {
        [xml]$shellMarkupXml = Get-Content -Raw -LiteralPath $shellMarkup.FullName
        foreach ($shellMarkupNode in @($shellMarkupXml.SelectNodes('//*'))) {
            Assert-Condition ($shellMarkupNode.LocalName -notmatch '(^|\.)(InputBindings|KeyBinding|MouseBinding|EventSetter|EventTrigger|Behaviors)$') "$($shellMarkup.Name) <$($shellMarkupNode.LocalName)> must not carry an input binding, event setter or behavior (issue #351)."
        }
    }
    $wpdStageSourceFiles = @(
        'ViewModels/WpdLiveStageViewModel.cs', 'ViewModels/WpdLivePaneViewModel.cs',
        'Hardware/WpdLiveFrameCheck.cs', 'Hardware/IWpdAgentHost.cs')
    foreach ($wpdStageSourceFile in $wpdStageSourceFiles) {
        $wpdStageSourceText = Get-Content -Raw -LiteralPath (Join-Path $shellRoot $wpdStageSourceFile)
        foreach ($forbiddenPattern in @('DllImport', 'LibraryImport', 'ComImport', 'GetEnvironmentVariable', 'Registry', 'Process\.', 'Environment\.', 'File\.', 'Directory\.', 'FileStream', 'StreamWriter', '\.Save\(', 'Marshal\.')) {
            Assert-Condition ($wpdStageSourceText -cnotmatch $forbiddenPattern) "$wpdStageSourceFile must not contain '$forbiddenPattern': the stage reaches the Agent only through its client and holds pictures in memory (issue #351)."
        }
    }
    $wpdStageText = Get-Content -Raw -LiteralPath (Join-Path $shellRoot 'ViewModels/WpdLiveStageViewModel.cs')
    Assert-Condition (([regex]::Matches($wpdStageText, '\.PressAsync\(')).Count -eq 2 -and ([regex]::Matches($wpdStageText, '_client\.PressAsync\(WpdPress\.StopLive')).Count -eq 1) 'The WPD stage must press only through its one press method and the one stop for an Agent that is not trusted (issue #351).'
    Assert-Condition ($wpdStageText.Contains('public ICommand PrimaryActionCommand') -and -not $wpdStageText.Contains('ICommand StartLiveCommand')) 'The WPD stage must offer one button command (issue #351).'
    $wpdEntryPoints = @(Get-ChildItem -LiteralPath $shellRoot -Recurse -Filter '*.cs' | Where-Object { $_.FullName -notmatch '[\\/](obj|bin)[\\/]' } | Select-String -Pattern 'new WpdLiveStageViewModel\(|new WpdCameraAgentLifecycle\(')
    # The stage 1 stage stays for the test assembly (a window on a test root with a stage 1 host); the product's WPD route is the
    # joined video stage on the stage 2 life, so nothing makes the stage 1 life any more.
    Assert-Condition ($wpdEntryPoints.Count -eq 1 -and $wpdEntryPoints[0].Path.EndsWith('MainWindow.xaml.cs') -and $wpdEntryPoints[0].Line.Contains('new WpdLiveStageViewModel(')) 'The stage 1 stage must be made only by the window, on a stage 1 host that a test gives, and nothing may make the stage 1 Agent life (issue #351).'
    Assert-Condition (([regex]::Matches($appStartupTextEarly, 'wpdCameraAgentExecutablePath:')).Count -eq 1 -and $appStartupTextEarly.Contains('ApplicationLaunchMode.HardwareDualWpd => new MainWindow(')) 'App must reach the WPD window only through the WPD launch mode (issue #351).'
    $wpdStageNodes = @($windowXml.SelectNodes('//*[@*[local-name()="Name" and starts-with(., "WpdLiveStage_")]]'))
    Assert-Condition ($wpdStageNodes.Count -ge 4) "MainWindow.xaml must keep the WPD live stage; found only $($wpdStageNodes.Count) elements named WpdLiveStage_* (issue #351)."
    $wpdStageRoot = @($wpdStageNodes | Where-Object { $_.GetAttribute('Name', 'http://schemas.microsoft.com/winfx/2006/xaml') -eq 'WpdLiveStage_Root' })
    Assert-Condition ($wpdStageRoot.Count -eq 1) 'MainWindow.xaml must have one WpdLiveStage_Root (issue #351).'
    Assert-Condition ($wpdStageRoot[0].GetAttribute('Visibility').StartsWith('{Binding IsWpdLiveStageVisible')) 'The WPD stage must be shown only through IsWpdLiveStageVisible (issue #351).'
    $wpdCommandNodes = @($wpdStageRoot[0].SelectNodes('descendant-or-self::*[@Command]'))
    Assert-Condition ($wpdCommandNodes.Count -eq 1 -and $wpdCommandNodes[0].GetAttribute('Command') -eq '{Binding PrimaryActionCommand}' -and $wpdCommandNodes[0].LocalName -eq 'Button') 'The WPD stage must have exactly one command, the primary button (issue #351).'
    foreach ($wpdElement in @($wpdStageRoot[0].SelectNodes('descendant-or-self::*'))) {
        foreach ($wpdAttribute in @($wpdElement.Attributes)) {
            Assert-Condition (@('Click', 'MouseDown', 'PreviewMouseDown', 'MouseLeftButtonDown', 'MouseLeftButtonUp', 'Checked', 'Unchecked', 'CommandParameter') -notcontains $wpdAttribute.LocalName) "The WPD stage element <$($wpdElement.LocalName)> must not set $($wpdAttribute.LocalName): a press has one way out (issue #351)."
        }
    }
    foreach ($wpdBannedWord in @('同時', '同期')) {
        Assert-Condition (-not $wpdStageRoot[0].OuterXml.Contains($wpdBannedWord)) "The WPD live stage markup must not say '$wpdBannedWord' (issues #291, #351)."
        Assert-Condition (-not $wpdStageText.Contains($wpdBannedWord)) "The WPD live stage view model must not say '$wpdBannedWord' (issues #291, #351)."
    }
    # The route's overlays and the window controls (issue #351). The camera assignment overlay belongs to the SDK route:
    # the WPD route does not show it, yet keeps the assignment required so that hiding it opens no capture gate. The
    # window controls sit above every other direct child of the canvas, so no overlay can cover them.
    $xamlNamespace = 'http://schemas.microsoft.com/winfx/2006/xaml'
    $bindingOverlayRoot = @($windowXml.SelectNodes('//*[@*[local-name()="Name" and .="DualBindingOverlay"]]'))
    Assert-Condition ($bindingOverlayRoot.Count -eq 1 -and $bindingOverlayRoot[0].GetAttribute('Name', $xamlNamespace) -eq 'DualBindingOverlay') 'The camera assignment overlay must carry the name DualBindingOverlay (issue #351).'
    $bindingOverlayVisibility = $bindingOverlayRoot[0].GetAttribute('Visibility')
    Assert-Condition ($bindingOverlayVisibility.StartsWith('{Binding IsDualBindingOverlayVisible,') -and -not $bindingOverlayVisibility.Contains('DualBinding.IsOverlayVisible')) 'The camera assignment overlay must be shown through IsDualBindingOverlayVisible, not straight from DualBinding.IsOverlayVisible (issue #351).'
    Assert-Condition ($viewModelText -match 'public bool IsDualBindingOverlayVisible\s*=>\s*DualBinding\.IsOverlayVisible\s*&&\s*!IsWpdRoute;') 'IsDualBindingOverlayVisible must be DualBinding.IsOverlayVisible && !IsWpdRoute (issue #351).'
    Assert-Condition ($viewModelText -match 'isRequired:\s*isHardwareDual') 'The camera assignment must stay required in the hardware dual environment, on the WPD route too (issue #351).'
    Assert-Condition ($viewModelText -match 'public bool CanCapture\s*=>\s*!IsWpdRoute\s*&&') 'CanCapture must be closed on the WPD route before any other term (issue #351).'
    Assert-Condition ($viewModelText -match 'public bool CanChangeOperatingMode\s*=>\s*!IsWpdRoute\s*&&') 'The operating mode must not change on the WPD route (issue #351).'
    Assert-Condition ($viewModelText -match 'public void SelectStageCamera\(string alias\)\s*\{\s*if \(IsWpdRoute\)\s*\{[^}]*return;') 'The stage keys must do nothing on the WPD route (issue #351).'
    Assert-Condition ($viewModelText -match 'public bool IsBindingMenuVisible\s*=>\s*!IsWpdRoute;') 'The assignment menu entry must not be offered on the WPD route (issue #351).'
    # The history window can write an adoption of a result of the routes that capture: the WPD route opens none.
    Assert-Condition ($viewModelText -match 'public bool CanOpenHistoricalReview\s*=>\s*!IsWpdRoute\s*&&') 'The history window must not open on the WPD route (issue #351).'
    # The values and words of the routes that capture are shown on the WPD route only through members that say it: the
    # severity tags, the retry note, the footer and the capture record of the bottom band are not written into the
    # markup as fixed texts.
    Assert-Condition (@($windowXml.SelectNodes('//*[@Text="Blocker" or @Text="Caution"]')).Count -eq 0) 'The severity tags Blocker and Caution must be bound to the route aware labels (issue #351).'
    Assert-Condition (-not $windowText.Contains('Nikon D810')) 'The camera footer must come from CameraSpecFooterText, not from fixed markup text (issue #351).'
    $retryNote = @($windowXml.SelectNodes('//*[contains(@Text, "NO AUTO RETRY")]'))
    Assert-Condition ($retryNote.Count -eq 1 -and $retryNote[0].GetAttribute('Visibility').StartsWith('{Binding IsNoAutoRetryNoteVisible,')) 'The retry note of the capture routes must be shown through IsNoAutoRetryNoteVisible (issue #351).'
    $captureRecordRuns = @($windowXml.SelectNodes('//*[local-name()="Run" and (@Text="撮影ID " or @Text="原画像 " or @Text="合成 ")]'))
    Assert-Condition ($captureRecordRuns.Count -eq 3) 'The bottom band must hold the transaction id, originals and stitch parts (issue #351).'
    foreach ($captureRecordRun in $captureRecordRuns) {
        Assert-Condition ($captureRecordRun.ParentNode.GetAttribute('Visibility').StartsWith('{Binding IsStatusBarCaptureRecordVisible,')) 'The capture record of the bottom band must be shown through IsStatusBarCaptureRecordVisible (issue #351).'
    }
    Assert-Condition ($viewModelText -match 'public bool IsStatusBarCaptureRecordVisible\s*=>\s*!IsWpdRoute;') 'The bottom band shows no capture record on the WPD route (issue #351).'
    Assert-Condition ($viewModelText -match 'public bool IsNoAutoRetryNoteVisible\s*=>\s*!IsWpdRoute;') 'The retry note of the capture routes is not shown on the WPD route (issue #351).'
    # The setup badge keeps its accent colours on the routes that judge the setup and is drawn plainly on the WPD route.
    Assert-Condition ($viewModelText -match 'public bool IsSetupStatusEmphasized\s*=>\s*!IsWpdRoute;' -and ([regex]::Matches($windowText, '\{Binding IsSetupStatusEmphasized\}')).Count -eq 2) 'The setup badge must be drawn plainly on the WPD route, through IsSetupStatusEmphasized (issue #351).'
    # The spoken name of the focus panel's reason is route aware: the other routes keep their words, from the view model.
    Assert-Condition ($windowText.Contains('{Binding FocusPanelUnavailableAutomationName}') -and $viewModelText.Contains('フォーカスパネル 実機モードでは無効表示 fail-closed 理由')) 'The focus panel reason must keep its spoken name for the routes that capture, through FocusPanelUnavailableAutomationName (issue #31).'
    $bindingMenuNode = @($windowXml.SelectNodes('//*[@*[local-name()="Command" and .="{Binding ShowBindingDemoCommand}"]]'))
    Assert-Condition ($bindingMenuNode.Count -eq 1 -and $bindingMenuNode[0].GetAttribute('Visibility').StartsWith('{Binding IsBindingMenuVisible,')) 'The assignment menu entry must be shown through IsBindingMenuVisible (issue #351).'
    foreach ($beginBindingNode in @($windowXml.SelectNodes('//*[@*[contains(., "BeginBindingCommand")]]'))) {
        Assert-Condition ($null -ne $beginBindingNode.SelectSingleNode('ancestor-or-self::*[@*[local-name()="Name" and .="DualBindingOverlay"]]')) 'The command that starts the camera assignment may be reached only from inside the assignment overlay (issue #351).'
    }
    $rootCanvasNode = @($windowXml.SelectNodes('//*[@*[local-name()="Name" and .="RootCanvas"]]'))
    Assert-Condition ($rootCanvasNode.Count -eq 1) 'MainWindow.xaml must have one RootCanvas (issue #351).'
    $canvasChildren = @($rootCanvasNode[0].ChildNodes | Where-Object { $_.NodeType -eq 'Element' -and $_.LocalName -notlike 'Grid.*' })
    $titleBarNode = @($canvasChildren | Where-Object { $_.GetAttribute('Name', $xamlNamespace) -eq 'TitleBar' })
    Assert-Condition ($titleBarNode.Count -eq 1) 'The canvas must have one direct child named TitleBar (issue #351).'
    $titleBarZ = if ($titleBarNode[0].HasAttribute('Panel.ZIndex')) { [int]$titleBarNode[0].GetAttribute('Panel.ZIndex') } else { 0 }
    $otherZ = @($canvasChildren | Where-Object { -not [object]::ReferenceEquals($_, $titleBarNode[0]) } | ForEach-Object { if ($_.HasAttribute('Panel.ZIndex')) { [int]$_.GetAttribute('Panel.ZIndex') } else { 0 } })
    Assert-Condition ($otherZ.Count -ge 3 -and $titleBarZ -gt ($otherZ | Measure-Object -Maximum).Maximum) "The title bar (ZIndex $titleBarZ) must sit above every other direct child of the canvas (highest $(($otherZ | Measure-Object -Maximum).Maximum)) (issue #351)."
    $closeNode = @($titleBarNode[0].SelectNodes('.//*[@*[local-name()="Name" and .="TitleBar_CloseButton"]]'))
    Assert-Condition ($closeNode.Count -eq 1 -and $closeNode[0].LocalName -eq 'Button' -and $closeNode[0].GetAttribute('Click') -eq 'CloseWindow_Click') 'The close button must be named TitleBar_CloseButton, sit in the title bar and call CloseWindow_Click (issue #351).'
    # The title bar carries the window controls and the consent chip only: no menu, and no command other than the one
    # that reopens the consent; the only handlers are the three window buttons.
    Assert-Condition (@($titleBarNode[0].SelectNodes('.//*[local-name()="Menu" or local-name()="MenuItem" or local-name()="ContextMenu"]')).Count -eq 0) 'The title bar must not hold a menu (issue #351).'
    $titleBarCommands = @($titleBarNode[0].SelectNodes('descendant-or-self::*/@Command') | ForEach-Object { $_.Value })
    Assert-Condition ($titleBarCommands.Count -eq 1 -and $titleBarCommands[0] -eq '{Binding ShowConsentCommand}') 'The title bar may carry only the command that reopens the consent (issue #351).'
    $titleBarClicks = @($titleBarNode[0].SelectNodes('descendant-or-self::*/@Click') | ForEach-Object { $_.Value } | Sort-Object)
    Assert-Condition (($titleBarClicks -join ',') -eq 'CloseWindow_Click,MaximizeWindow_Click,MinimizeWindow_Click') "The title bar may handle only the three window buttons; found: $($titleBarClicks -join ',') (issue #351)."
    # A window for tests may be built in the hardware dual environment only from the test assembly: the application
    # reaches the window only through its public constructor, and the test constructor stays internal.
    $mainWindowCodeText = Get-Content -Raw -LiteralPath (Join-Path $RepositoryRoot 'src/m3/OperatorShell/MainWindow.xaml.cs')
    Assert-Condition ($mainWindowCodeText.Contains('internal MainWindow(string syntheticTestRoot, IWpdAgentHost wpdAgentHost, WpdLiveStageOptions? wpdLiveStageOptions)')) 'The window built for tests on a fake Agent life must stay internal (issue #351).'
    Assert-Condition ($mainWindowCodeText -match 'environment == DualCameraExecutionEnvironment\.HardwareDual && syntheticTestRoot is null\s*\?\s*HardwareSingleAppSessionLease\.Acquire\(\)') 'Only a window without a test root may take the exclusive session lease (issue #351).'
    Assert-Condition ($mainWindowCodeText.Contains('wpdAgentHost is WpdCameraAgentLifecycle')) 'A window on a test root must refuse the real Agent life (issue #351).'
    Assert-Condition ($mainWindowCodeText -match 'environment == DualCameraExecutionEnvironment\.HardwareDual && captureStage is null && _wpdAgentHost is null && compositeStage is null &&\s*syntheticTestRoot is null\)') 'The SDK Agent life must not be made for a window on a test root, nor for one with a WPD stage (issue #351).'
    foreach ($testWindowWord in @('syntheticTestRoot', 'IWpdAgentHost', 'WpdLiveStageOptions')) {
        Assert-Condition (-not $appStartupTextEarly.Contains($testWindowWord)) "App.xaml.cs must not reach the window built for tests ('$testWindowWord') (issue #351)."
    }
    $windowCreations = @(Get-ChildItem -LiteralPath $shellRoot -Recurse -Filter '*.cs' | Where-Object { $_.FullName -notmatch '[\\/](obj|bin)[\\/]' } | Select-String -Pattern 'new MainWindow\(' | ForEach-Object { $_.Path } | Sort-Object -Unique)
    Assert-Condition (@($windowCreations | Where-Object { -not ($_.EndsWith('App.xaml.cs') -or $_.EndsWith('LaunchWindow.xaml.cs')) }).Count -eq 0) 'Only App and the launch window may create the operator window (issue #351).'
    # Issue #351: the public window composes the stage 3 capture route. The earlier joined video stage is kept for isolated tests.
    $compositeStagePath = Join-Path $shellRoot 'ViewModels/WpdCompositeStageViewModel.cs'
    $compositeStageText = Get-Content -Raw -LiteralPath $compositeStagePath
    Assert-Condition ($mainWindowCodeText.Contains('internal MainWindow(string syntheticTestRoot, WpdCompositeStageViewModel compositeStage)')) 'The window with the joined video stage must stay internal (issue #351).'
    Assert-Condition ($mainWindowCodeText -match 'if \(compositeStage is not null &&\s*\(environment != DualCameraExecutionEnvironment\.HardwareDual \|\| syntheticTestRoot is null \|\|\s*compositeStage\.StartsRealAgent \|\| wpdAgentHost is not null\)\)') 'The stage 2 test window requires a hardware-dual environment, isolated root and fake Agent (issue #351).'
    Assert-Condition ($mainWindowCodeText -match 'captureStage\.StartsRealAgent != \(syntheticTestRoot is null\)') 'The stage 3 product window requires a real lifecycle and the test window requires a fake one (issue #351).'
    Assert-Condition ($mainWindowCodeText -match 'if \(captureStage is not null &&\s*\(environment != DualCameraExecutionEnvironment\.HardwareDual \|\| wpdAgentHost is not null \|\| compositeStage is not null\)\)') 'The stage 3 window requires the hardware-dual WPD route (issue #351).'
    Assert-Condition ($mainWindowCodeText -notmatch 'new\s+WpdCameraAgentLifecycle(?:V2)?\s*\(') 'The product uses only the stage 3 Agent life (issue #351).'
    # App.xaml.cs does not reach the stage: the window makes it. No launch option, setting, environment value or registry value picks
    # a stage, and the window reads none of them.
    foreach ($closedGateWord in @('WpdCompositeStage', 'WpdCameraAgentLifecycleV2', 'WpdCaptureStage', 'WpdCameraAgentLifecycleV3')) {
        Assert-Condition (-not $appStartupTextEarly.Contains($closedGateWord)) "The window must select the WPD implementation ('$closedGateWord') (issue #351)."
    }
    Assert-Condition ($appStartupTextEarly -notmatch '(?i)stage') 'App.xaml.cs must not choose a stage: no launch option, setting or variable picks one (issue #351).'
    Assert-Condition ($mainWindowCodeText -notmatch 'GetEnvironmentVariable|GetCommandLineArgs|Registry|Settings\.Default|ConfigurationManager') 'The window must not read an argument, an environment value, a setting or the registry (issue #351).'
    $stageMakers = @(Get-ChildItem -LiteralPath $shellRoot -Recurse -Filter '*.cs' | Where-Object { $_.FullName -notmatch '[\\/](obj|bin)[\\/]' -and $_.Name -ne 'MainWindow.xaml.cs' } | Select-String -Pattern 'new\s+Wpd(?:Capture|Composite)StageViewModel\s*\(|new\s+WpdCameraAgentLifecycleV[23]\s*\(')
    Assert-Condition ($stageMakers.Count -eq 0) 'The WPD lifecycle and stage are composed in the window (issue #351).'
    Assert-Condition (([regex]::Matches($mainWindowCodeText, 'new\s+WpdCaptureStageViewModel\s*\(')).Count -eq 1 -and ([regex]::Matches($mainWindowCodeText, 'new\s+WpdCameraAgentLifecycleV3\s*\(')).Count -eq 1) 'The window composes the capture stage and the stage 3 lifecycle in one place (issue #351).'
    Assert-Condition (([regex]::Matches($mainWindowCodeText, 'public MainWindow\(')).Count -eq 1 -and ([regex]::Matches($mainWindowCodeText, 'wpdCameraAgentExecutablePath is null')).Count -eq 1) 'The window must have one public constructor, and the stage must be made only there (issue #351).'
    Assert-Condition ($viewModelText -match 'internal bool IsWpdRoute\s*=>\s*WpdLiveStage is not null \|\| WpdCompositeStage is not null \|\| WpdCaptureStage is not null;') 'IsWpdRoute must be decided by the stages of the WPD route alone (issue #351).'
    # The joined video and its frames are shown and never written: nothing that holds the picture or asks for the frame
    # opens a file, the registry, the environment, a process or a native call, and nothing reads an argument to raise the stage.
    foreach ($pictureFile in @(Get-ChildItem -LiteralPath $shellRoot -Recurse -Filter '*.cs' | Where-Object { $_.FullName -notmatch '[\\/](obj|bin)[\\/]' })) {
        $pictureText = Get-Content -Raw -LiteralPath $pictureFile.FullName
        if ($pictureText -match 'GetCompositeFrameAsync|WpdV2CompositeFrameResult|PictureImage|WpdCompositeStage_') {
            foreach ($writePattern in @('DllImport', 'LibraryImport', 'ComImport', 'GetEnvironmentVariable', 'Registry', 'Process\.Start', 'ProcessStartInfo', 'Diagnostics\.Process', 'new\s+Process\b', 'Environment\.', 'File\.', 'FileInfo', 'OpenWrite', 'Directory\.', 'FileStream', 'StreamWriter', 'BinaryWriter', '\.Save\(', 'Marshal\.', 'GetCommandLineArgs')) {
                Assert-Condition ($pictureText -cnotmatch $writePattern) "$($pictureFile.Name) holds the joined picture and must not contain '$writePattern': the picture is shown, never written (issue #351)."
            }
        }
    }
    Assert-Condition (([regex]::Matches($compositeStageText, 'GetCompositeFrameAsync\(')).Count -eq 1) 'The joined picture is asked for in one place (issue #351).'
    Assert-Condition (([regex]::Matches($compositeStageText, 'GetFrameAsync\(')).Count -eq 1) 'A camera frame is asked for in one place (issue #351).'
    # Nothing that draws or encodes a picture exists in the operator app outside the simulated sources: the joined picture and the
    # frames of the cameras reach the screen as image sources and are never turned into a file (a window that read the picture
    # out of the screen and encoded it would hold none of the words above).
    $pictureEncoders = @(Get-ChildItem -LiteralPath $shellRoot -Recurse -Filter '*.cs' | Where-Object { $_.FullName -notmatch '[\\/](obj|bin|Simulated)[\\/]' } | Select-String -Pattern 'BitmapEncoder|RenderTargetBitmap')
    Assert-Condition ($pictureEncoders.Count -eq 0) "Nothing in the operator app outside Simulated may encode or draw a picture: $(@($pictureEncoders | ForEach-Object { $_.Path }) -join ', ') (issue #351)."
    Assert-Condition ($mainWindowCodeText -match 'captureRecoveryRunCount, null, null, null, null,\s*wpdCameraAgentExecutablePath is null\s*\?\s*null\s*:\s*new WpdCaptureStageViewModel\(new WpdCameraAgentLifecycleV3\(AppContext\.BaseDirectory, wpdCameraAgentExecutablePath\)\)\)') 'The public WPD window selects the real stage 3 lifecycle and capture stage (issue #351).'
    Assert-Condition (-not $compositeStageText.Contains('_unreadable')) 'A state that cannot be read has no flag of its own: it is the not-trusted path (issue #351).'
    # The view is held in one field. It starts as the joined video and changes only in the setter the screen's list binds to.
    Assert-Condition (([regex]::Matches($compositeStageText, '\b_viewMode\s*=(?!=)')).Count -eq 2 -and $compositeStageText.Contains('private WpdCompositeViewMode _viewMode = WpdCompositeViewMode.Joined;')) 'The view must start as the joined video and change only in its setter (issue #351).'
    Assert-Condition (([regex]::Matches($compositeStageText, 'new\(WpdCompositeViewMode\.(Joined|PerCamera),')).Count -eq 2) 'The view switch offers exactly two choices (issue #351).'
    # What can be pressed in the joined video stage: one button command and one hand step command, and no handler of any other kind.
    $compositeNodes = @($windowXml.SelectNodes('//*[@*[local-name()="Name" and starts-with(., "WpdCompositeStage_")]]'))
    Assert-Condition ($compositeNodes.Count -ge 12) "MainWindow.xaml must keep the joined video stage; found only $($compositeNodes.Count) elements named WpdCompositeStage_* (issue #351)."
    $compositeRoot = @($compositeNodes | Where-Object { $_.GetAttribute('Name', 'http://schemas.microsoft.com/winfx/2006/xaml') -eq 'WpdCompositeStage_Root' })
    Assert-Condition ($compositeRoot.Count -eq 1 -and $compositeRoot[0].GetAttribute('Visibility').StartsWith('{Binding IsWpdCompositeStageVisible')) 'The joined video stage must be shown only through IsWpdCompositeStageVisible (issue #351).'
    # The view switch: one list of two choices bound to the stage, and nothing else to press. The level place is always there,
    # with its fixed sentence shown by the stage while no status exists; the band shows only with a status in the joined view.
    function Get-CompositeNode([string]$name) { @($compositeNodes | Where-Object { $_.GetAttribute('Name', 'http://schemas.microsoft.com/winfx/2006/xaml') -eq $name }) }
    $viewModeNode = @(Get-CompositeNode 'WpdCompositeStage_ViewMode')
    Assert-Condition ($viewModeNode.Count -eq 1 -and $viewModeNode[0].LocalName -eq 'ListBox' -and $viewModeNode[0].GetAttribute('ItemsSource') -eq '{Binding WpdCompositeStage.ViewModeOptions}' -and $viewModeNode[0].GetAttribute('SelectedValue') -eq '{Binding WpdCompositeStage.SelectedViewMode, Mode=TwoWay}' -and -not $viewModeNode[0].HasAttribute('Command') -and -not $viewModeNode[0].HasAttribute('ItemContainerStyle')) 'The view switch must be one list bound to the stage with no command and no handler (issue #351).'
    $levelNode = @(Get-CompositeNode 'WpdCompositeStage_Level')
    Assert-Condition ($levelNode.Count -eq 1 -and -not $levelNode[0].HasAttribute('Visibility')) 'The level place must always be shown (issue #351).'
    $levelNotShownNode = @(Get-CompositeNode 'WpdCompositeStage_LevelNotShown')
    Assert-Condition ($levelNotShownNode.Count -eq 1 -and $levelNotShownNode[0].GetAttribute('Text') -eq '{Binding WpdCompositeStage.LevelNotShownText}' -and $levelNotShownNode[0].GetAttribute('Visibility').StartsWith('{Binding WpdCompositeStage.IsLevelNotShownVisible')) 'The level place must show the screen''s fixed sentence while there is no status (issue #351).'
    $bandNode = @(Get-CompositeNode 'WpdCompositeStage_Band')
    Assert-Condition ($bandNode.Count -eq 1 -and $bandNode[0].GetAttribute('Visibility').StartsWith('{Binding WpdCompositeStage.IsBandVisible')) 'The band must show only through the stage''s own decision (issue #351).'
    $panesNode = @(Get-CompositeNode 'WpdCompositeStage_Panes')
    Assert-Condition ($panesNode.Count -eq 1 -and $panesNode[0].GetAttribute('ItemsSource') -eq '{Binding WpdCompositeStage.Panes}' -and $panesNode[0].GetAttribute('Visibility').StartsWith('{Binding WpdCompositeStage.IsPerCameraViewSelected')) 'The cameras one by one must show only in the per-camera view (issue #351).'
    # The cameras one by one use a copy of the stage 1 frame, badge and pane templates (the stage 1 markup is left as it is). The copy
    # must not drift: with the key names set aside and the comments and white space dropped, each pair is the same markup.
    $templateKeyNames = [ordered]@{
        'WpdLiveFrameStyle' = '#Frame'; 'WpdCompositeStage_FrameStyle' = '#Frame'
        'WpdLiveBadgeStyle' = '#Badge'; 'WpdCompositeStage_BadgeStyle' = '#Badge'
        'WpdLivePaneTemplate' = '#Pane'; 'WpdCompositeStage_PaneTemplate' = '#Pane'
    }
    function Get-TemplateMarkup([string]$key) {
        $resourceNodes = @($windowXml.SelectNodes("//*[@*[local-name()='Key' and .='$key']]"))
        Assert-Condition ($resourceNodes.Count -eq 1) "MainWindow.xaml must have exactly one resource keyed $key (issue #351)."
        $copy = $resourceNodes[0].CloneNode($true)
        foreach ($commentNode in @($copy.SelectNodes('.//comment()'))) { [void]$commentNode.ParentNode.RemoveChild($commentNode) }
        $markup = $copy.OuterXml
        foreach ($keyName in $templateKeyNames.Keys) { $markup = $markup.Replace($keyName, $templateKeyNames[$keyName]) }
        return ($markup -replace '\s+', ' ')
    }
    foreach ($templatePair in @(@('WpdLiveFrameStyle', 'WpdCompositeStage_FrameStyle'), @('WpdLiveBadgeStyle', 'WpdCompositeStage_BadgeStyle'), @('WpdLivePaneTemplate', 'WpdCompositeStage_PaneTemplate'))) {
        Assert-Condition ((Get-TemplateMarkup $templatePair[0]) -ceq (Get-TemplateMarkup $templatePair[1])) "$($templatePair[1]) must be the same markup as $($templatePair[0]) apart from its name (issue #351)."
    }
    # The joined video stage's route offers no automatic adjustment: the product's camera program has nothing to start, and a button
    # that cannot be pressed would be the one thing on the screen that says otherwise. The place is shown by the same single decision
    # as the side panel's hand step place, which is false while the joined video stage is on the screen.
    $autoAdjustSlot = @($windowXml.SelectNodes('//*[@*[local-name()="Name" and .="IntegrationSlot_AutoAdjust"]]'))
    Assert-Condition ($autoAdjustSlot.Count -eq 1 -and $autoAdjustSlot[0].GetAttribute('Visibility').StartsWith('{Binding IsAutoAdjustSlotVisible,')) 'The automatic adjustment place must be shown only through IsAutoAdjustSlotVisible (issue #351).'
    Assert-Condition ($viewModelText -match 'private bool IsSidePanelOfStageOneRoute\s*=>\s*WpdCompositeStage is null && WpdCaptureStage is null;') 'The side panel places for the stage 1 route must follow one decision (issue #351).'
    Assert-Condition ($viewModelText -match 'public bool IsAutoAdjustSlotVisible\s*=>\s*IsSidePanelOfStageOneRoute;' -and $viewModelText -match 'public bool IsPositionStepSlotVisible\s*=>\s*IsSidePanelOfStageOneRoute;') 'The automatic adjustment place and the hand step place must follow the same decision (issue #351).'
    $stepDirections = @()
    foreach ($compositeElement in @($compositeRoot[0].SelectNodes('descendant-or-self::*'))) {
        Assert-Condition ($compositeElement.LocalName -notmatch '(^|\.)(InputBindings|KeyBinding|MouseBinding|EventSetter|EventTrigger|Behaviors)$') "The joined video stage element <$($compositeElement.LocalName)> must not carry an input binding, event setter or behavior (issue #351)."
        foreach ($compositeAttribute in @($compositeElement.Attributes)) {
            Assert-Condition (@('Click', 'MouseDown', 'PreviewMouseDown', 'MouseLeftButtonDown', 'MouseLeftButtonUp', 'Checked', 'Unchecked') -notcontains $compositeAttribute.LocalName) "The joined video stage element <$($compositeElement.LocalName)> must not set $($compositeAttribute.LocalName): a press has one way out, a command (issue #351)."
        }
        if ($compositeElement.HasAttribute('Command')) {
            $commandBinding = $compositeElement.GetAttribute('Command')
            Assert-Condition ($compositeElement.LocalName -eq 'Button') 'Only a button of the joined video stage may bind a command (issue #351).'
            if ($commandBinding -eq '{Binding WpdCompositeStage.StepCommand}') {
                $stepDirections += $compositeElement.GetAttribute('CommandParameter')
            } else {
                Assert-Condition ($commandBinding -eq '{Binding WpdCompositeStage.PrimaryActionCommand}' -and -not $compositeElement.HasAttribute('CommandParameter')) "The joined video stage may bind only its one button command and its hand step command; found '$commandBinding' (issue #351)."
            }
        }
    }
    Assert-Condition ((($stepDirections | Sort-Object) -join ',') -eq 'Down,Left,Right,RotateCcw,RotateCw,Up') "The joined video stage must have one button for each of the six directions of a hand step; found: $($stepDirections -join ',') (issue #351)."
    Assert-Condition ((@($compositeRoot[0].SelectNodes('descendant-or-self::*[@Command]')).Count) -eq 7) 'The joined video stage must bind exactly seven commands: the live button and the six hand steps (issue #351).'
    $wpdCaptureStageText = Get-Content -Raw -LiteralPath (Join-Path $RepositoryRoot 'src/m3/OperatorShell/ViewModels/WpdCaptureStageViewModel.cs')
    Assert-Condition ($wpdCaptureStageText -notmatch '_cameraInspectionRequired\s*=' -and $wpdCaptureStageText.Contains('WpdStage3CaptureControls.CaptureBlocker(_state)')) 'Stage 3 camera holds must come from the Agent state (issue #351).'
    Assert-Condition (([regex]::Matches($wpdCaptureStageText, 'client\.ReleaseCameraHoldAsync\(')).Count -eq 1) 'The Stage 3 screen must send a release from one confirmed action (issue #351).'
    Assert-Condition ($wpdCaptureStageText -notmatch 'GetEnvironmentVariable|GetCommandLineArgs|Registry|ConfigurationManager|Settings\.Default') 'The Stage 3 screen must obtain the stage from the Agent hello (issue #351).'
    # Contracts build the WPD shell in one place only, so no contract builds a composition the product never builds.
    $wpdContractsText = Get-Content -Raw -LiteralPath (Join-Path $RepositoryRoot 'tests/m3/OperatorShellTests/WpdLiveStageContracts.cs')
    Assert-Condition (([regex]::Matches($wpdContractsText, 'wpdLiveStage:')).Count -eq 1 -and $wpdContractsText.Contains('private static class WpdRouteShell')) 'WpdLiveStageContracts must pass a WPD stage to a shell in one helper only (issue #351).'
    # Route switch for the WPD dual path (issue #351). The switch exists only as a build property; the launch
    # option is recognized only when it is on; the application reads only the build-time value.
    $shellProjectText = Get-Content -Raw -LiteralPath $shellProject
    $appStartupText = Get-Content -Raw -LiteralPath (Join-Path $RepositoryRoot 'src/m3/OperatorShell/App.xaml.cs')
    $switchDefault = @($shellProjectXml.SelectNodes('//PropertyGroup/A0EnableWpdDualPath'))
    Assert-Condition ($switchDefault.Count -eq 1 -and $switchDefault[0].InnerText -eq 'false') 'A0EnableWpdDualPath must default to false in the operator shell project (issue #351).'
    foreach ($defineConstants in @($shellProjectXml.SelectNodes('//PropertyGroup/DefineConstants'))) {
        Assert-Condition ($defineConstants.GetAttribute('Condition') -eq "'`$(A0EnableWpdDualPath)' == 'true'") 'DefineConstants may be set in the operator shell project only under the A0EnableWpdDualPath switch (issue #351).'
    }
    foreach ($agentContent in @($shellProjectXml.SelectNodes('//ItemGroup[Content[contains(@Include, "WpdCameraAgent")]]'))) {
        $agentCondition = $agentContent.GetAttribute('Condition')
        Assert-Condition ($agentCondition.Contains("'`$(A0EnableWpdDualPath)' == 'true'") -and $agentCondition.Contains('Exists(')) 'The WPD Agent may be copied only when the switch is on and the file exists (issue #351).'
    }
    Assert-Condition ($appStartupText.Contains('case WpdDualOptionName when wpdDualPathEnabled:') -and $appStartupText.Contains('public const string WpdDualOptionName = "--hardware-dual-wpd";')) 'The WPD launch option must be a switch-guarded case that has no other spelling (issue #351).'
    Assert-Condition (([regex]::Matches($appStartupText, '--hardware-dual-wpd')).Count -eq 1) 'The WPD launch option literal must appear only in its constant (issue #351).'
    Assert-Condition (-not ($appStartupText -match 'GetEnvironmentVariable|Registry|Microsoft\.Win32|AppSettings|ConfigurationManager')) 'App.xaml.cs must not open the route through the environment, registry or settings (issue #351).'
    Assert-Condition ($appStartupText.Contains('internal static ApplicationLaunchOptions Parse(') -and $appStartupText.Contains('Parse(arguments, baseDirectory, WpdDualPathCompiledIn);')) 'The overload that takes the switch value must stay internal and the public Parse must pass the build-time value (issue #351).'
    $parseCallers = @(Get-ChildItem -LiteralPath (Join-Path $RepositoryRoot 'src/m3') -Recurse -Filter '*.cs' | Where-Object { $_.FullName -notmatch '[\\/](obj|bin)[\\/]' } | Select-String -Pattern 'ApplicationLaunchOptions\.Parse\(')
    Assert-Condition ($parseCallers.Count -eq 1 -and $parseCallers[0].Line.Contains('ApplicationLaunchOptions.Parse(eventArgs.Args, AppContext.BaseDirectory)')) 'The application must call only the two-argument ApplicationLaunchOptions.Parse (issue #351).'
    $switchEnvironmentBefore = $env:A0EnableWpdDualPath
    try {
        $env:A0EnableWpdDualPath = $null
        $evaluationOff = (& $dotnet.Source msbuild $shellProject -getProperty:DefineConstants -getItem:Content "-p:Configuration=$Configuration" -nologo) | ConvertFrom-Json
        $evaluationOn = (& $dotnet.Source msbuild $shellProject -getProperty:DefineConstants -getItem:Content "-p:Configuration=$Configuration" -p:A0EnableWpdDualPath=true -nologo) | ConvertFrom-Json
    }
    finally {
        $env:A0EnableWpdDualPath = $switchEnvironmentBefore
    }
    Assert-Condition (-not $evaluationOff.Properties.DefineConstants.Contains('A0_WPD_DUAL_PATH')) 'A build without the switch must not define A0_WPD_DUAL_PATH (issue #351).'
    Assert-Condition ($evaluationOn.Properties.DefineConstants.Split(';') -contains 'A0_WPD_DUAL_PATH') 'A build with A0EnableWpdDualPath=true must define A0_WPD_DUAL_PATH (issue #351).'
    Assert-Condition (@($evaluationOff.Items.Content | Where-Object { $_.Link -eq 'A0CameraStitcher.WpdCameraAgent.exe' }).Count -eq 0) 'A build without the switch must not copy the WPD Agent (issue #351).'
    $wpdAgentBuilt = Test-Path -LiteralPath (Join-Path $RepositoryRoot "build/wpf-wpd-agent/$Configuration/A0CameraStitcher.WpdCameraAgent.exe") -PathType Leaf
    Assert-Condition ((@($evaluationOn.Items.Content | Where-Object { $_.Link -eq 'A0CameraStitcher.WpdCameraAgent.exe' }).Count -eq 1) -eq $wpdAgentBuilt) 'With the switch on, the WPD Agent must be copied if and only if it has been built (issue #351).'
    # The symbol may arrive only through the switch: a symbol given another way, or a switch value that is not exactly
    # "true", stops the build (the target is run on its own here so no adapter is built).
    Assert-Condition (@($shellProjectXml.SelectNodes('//Target[@Name="A0RejectWpdDualSymbolWithoutSwitch"]')).Count -eq 1) 'The operator shell project must stop a build that defines A0_WPD_DUAL_PATH without the switch (issue #351).'
    $symbolWithoutSwitch = @(& $dotnet.Source msbuild $shellProject -t:A0RejectWpdDualSymbolWithoutSwitch "-p:Configuration=$Configuration" '-p:DefineConstants=A0_WPD_DUAL_PATH' -nologo -v:q 2>&1)
    Assert-Condition ($LASTEXITCODE -ne 0) 'A build that defines A0_WPD_DUAL_PATH without the switch must stop (issue #351).'
    Assert-Condition ((($symbolWithoutSwitch | ForEach-Object { "$_" }) -join "`n").Contains('A0_WPD_DUAL_PATH may be defined only by')) 'The build that defines A0_WPD_DUAL_PATH without the switch must stop with the target message, not for another reason (issue #351).'
    $symbolWithOddSwitch = @(& $dotnet.Source msbuild $shellProject -t:A0RejectWpdDualSymbolWithoutSwitch "-p:Configuration=$Configuration" '-p:A0EnableWpdDualPath=TRUE' -nologo -v:q 2>&1)
    Assert-Condition ($LASTEXITCODE -ne 0) 'A switch value that is not exactly true must not define A0_WPD_DUAL_PATH quietly (issue #351).'
    Assert-Condition ((($symbolWithOddSwitch | ForEach-Object { "$_" }) -join "`n").Contains('A0_WPD_DUAL_PATH may be defined only by')) 'The build with a switch value that is not exactly true must stop with the target message, not for another reason (issue #351).'
    $symbolWithSwitch = @(& $dotnet.Source msbuild $shellProject -t:A0RejectWpdDualSymbolWithoutSwitch "-p:Configuration=$Configuration" '-p:A0EnableWpdDualPath=true' -nologo -v:q 2>&1)
    Assert-Condition ($LASTEXITCODE -eq 0) "The switch set to true must be accepted: $($symbolWithSwitch -join [Environment]::NewLine)"
    # The symbol is never defined inside a source file: only the switch may define it.
    $symbolDefinedInSource = @(Get-ChildItem -LiteralPath (Join-Path $RepositoryRoot 'src/m3') -Recurse -Filter '*.cs' | Where-Object { $_.FullName -notmatch '[\\/](obj|bin)[\\/]' } | Select-String -Pattern '#\s*define\s+A0_WPD_DUAL_PATH')
    Assert-Condition ($symbolDefinedInSource.Count -eq 0) 'A0_WPD_DUAL_PATH must not be defined with #define in a source file (issue #351).'
    Write-Host 'M3 simulated foundation, formal DualCamera JPEG product flow, and SingleCamera regression passed validation.'
    exit 0
}
catch {
    Write-Error "M3 simulated validation failed: $($_.Exception.Message)"
    exit 1
}
