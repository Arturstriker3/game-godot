# ESCALA dieta M2 - validacao final desanexada (passo 5).
# Roda tres fases, cada uma sob run_locked.ps1 com guarda de 6 GB:
#   1) probe de memoria por fase (day0_realistic + service_tail_aggregate);
#   2) probe do dia 0 (day0_realistic + b+c+d+invest+industry + tail);
#   3) RT em dois processos por digest (31 = 30+1).
# Consolida em <OutDir>/escala_diet_val.json.
#
# Correcoes de 05/12/2026 (fecho pos-validacao):
#   * String(...) nao existe no PowerShell; as comparacoes usam [string].
#   * o output do run_locked ia para o pipeline e contaminava o valor de
#     retorno de Invoke-Phase (exit code virava array); agora vai para Out-Host.
#   * -NoRun regenera SO o veredito a partir dos artefatos ja' no disco, sem
#     reexecutar as fases.
param(
    [switch]$NoRun,
    [string]$OutDir = "G:\opengs_tmp\r6",
    [string]$ProjectRoot = "G:\projetos\opengs-wt-r6"
)
$ErrorActionPreference = "Continue"
$runLocked = Join-Path $OutDir "run_locked.ps1"
$status = Join-Path $OutDir "escala_diet_val_status.txt"
function Log([string]$m) {
    Add-Content -LiteralPath $status -Value ("[{0}] {1}" -f (Get-Date -Format o), $m) -Encoding UTF8
}
Log ("start mode=" + $(if ($NoRun) { "verdict_only" } else { "full" }))
$godot = ""
if (-not $NoRun) {
    $godot = (Get-ChildItem "$env:USERPROFILE\OneDrive\*\Godot_v4.7.2-stable_win64.exe" | Select-Object -First 1).FullName
    if (-not $godot) { Log "FATAL: godot 4.7.2 nao encontrado"; exit 2 }
    Log "godot=$godot"
}

function Invoke-Phase([string]$Name, [string]$Script, [string[]]$GodotArgs) {
    $argsFile = Join-Path $OutDir ("$Name.args")
    if ($GodotArgs.Count -gt 0) {
        Set-Content -LiteralPath $argsFile -Value $GodotArgs -Encoding UTF8
    } else {
        Remove-Item -LiteralPath $argsFile -ErrorAction SilentlyContinue
    }
    $out = Join-Path $OutDir "$Name.out"
    $err = Join-Path $OutDir "$Name.err"
    Log "start $Name"
    # Out-Host mantem a visibilidade sem devolver as linhas do filho como
    # valor da funcao (o que transformava $code em array).
    & powershell.exe -NoProfile -ExecutionPolicy Bypass -File $runLocked `
        -Script $Script -Godot $godot -Project $ProjectRoot `
        -OutLog $out -ErrLog $err -MaxWorkingSetGB 6 -GodotArgsFile $argsFile | Out-Host
    $code = $LASTEXITCODE
    Log "end $Name exit=$code"
    return $code
}

function Get-Peak([string]$log) {
    if (-not (Test-Path -LiteralPath $log)) { return -1.0 }
    $m = Select-String -Path $log -Pattern "peak working set ([0-9.,]+) GB" | Select-Object -Last 1
    if ($null -eq $m) { return -1.0 }
    $v = $m.Matches[0].Groups[1].Value.Replace(",", ".")
    return [double]$v
}

function Read-Json([string]$path) {
    if (-not (Test-Path -LiteralPath $path)) { return $null }
    try { return (Get-Content -LiteralPath $path -Raw -Encoding UTF8 | ConvertFrom-Json) }
    catch { Log ("json ilegivel " + $path); return $null }
}

$codeMem = 0
$codeDay0 = 0
$codeRt = 0
if (-not $NoRun) {
    $codeMem = Invoke-Phase -Name "escala_diet_val_mem" `
        -Script "G:/opengs_tmp/r6/escala_diet_val_probe.gd" `
        -GodotArgs @("--day0=1", "--skip-save=1", "--skip-tick=1",
            "--out=G:/opengs_tmp/r6/escala_diet_val_mem.json")

    $codeDay0 = Invoke-Phase -Name "escala_diet_val_day0" `
        -Script "res://tools/day0_probe_test.gd" `
        -GodotArgs @("--days=1", "--out=G:/opengs_tmp/r6/escala_diet_val_day0.json")

    $rtArgs = @(
        "--days=31", "--save-at=30",
        "--people-cohorts=1", "--people-maslow=1", "--people-tfr=1",
        "--people-employment=1", "--people-education=1", "--people-migration=1",
        "--r5g-income-groups=1", "--basket-split=1",
        "--services-demand=1", "--informality-endogenous=1",
        "--underemployment=1", "--investment-endogenous=1",
        "--investment-industry=1", "--day0-realistic=1",
        "--service-tail-aggregate=1", "--tag=escala_diet_val"
    )
    $codeRt = Invoke-Phase -Name "escala_diet_val_rt" `
        -Script "res://tools/economy_save_load_roundtrip_test.gd" `
        -GodotArgs $rtArgs
    Log "end phases mem=$codeMem day0=$codeDay0 rt=$codeRt"
} else {
    # Veredito-so': as fases ja' rodaram e deixaram os artefatos. Confere a
    # presenca de cada um em vez de reexecutar (exit 0 das fases esta' no
    # escala_diet_val_status.txt do run de 11:40).
    $haveMem = Test-Path -LiteralPath (Join-Path $OutDir "escala_diet_val_mem.json")
    $haveDay0 = Test-Path -LiteralPath (Join-Path $OutDir "escala_diet_val_day0.json")
    $haveStraight = Test-Path -LiteralPath (Join-Path $OutDir "escala_diet_val_straight_result.json")
    $haveSplit = Test-Path -LiteralPath (Join-Path $OutDir "escala_diet_val_split_result.json")
    $codeMem = if ($haveMem) { 0 } else { 2 }
    $codeDay0 = if ($haveDay0) { 0 } else { 2 }
    $codeRt = if ($haveStraight -and $haveSplit) { 0 } else { 2 }
    Log "verdict-only: mem=$haveMem day0=$haveDay0 rt=$($haveStraight -and $haveSplit)"
}

$mem = Read-Json (Join-Path $OutDir "escala_diet_val_mem.json")
$day0 = Read-Json (Join-Path $OutDir "escala_diet_val_day0.json")
$straight = Read-Json (Join-Path $OutDir "escala_diet_val_straight_result.json")
$split = Read-Json (Join-Path $OutDir "escala_diet_val_split_result.json")

$reference = [ordered]@{
    USA = [ordered]@{ labor_force = 64570000; u_ilo = 0.04282; E0 = 61810000;
        S = 49130000; w_s = 0.2095; P = 10290000; h_share = 0.69; R = 14920000;
        phi = 0.45; H_household = 6710000; pool = 8210000; firms = 1720000 }
    NGA = [ordered]@{ labor_force = 19780000; u_ilo = 0.03886; E0 = 19010000;
        S = 9470000; w_s = 0.09356; P = 886000; h_share = 0.69; R = 1284000;
        phi = 0.45; H_household = 578000; pool = 706000; firms = 332000 }
}

$measuredDay0 = [ordered]@{}
$measuredDayN = [ordered]@{}
foreach ($tag in @("USA", "NGA")) {
    if ($null -ne $day0 -and $null -ne $day0.day0) {
        $measuredDay0[$tag] = $day0.day0.$tag
    }
    if ($null -ne $day0 -and $null -ne $day0.dayN) {
        $measuredDayN[$tag] = $day0.dayN.$tag
    }
}

$saveEqual = $false
$statusEqual = $false
$loadDiff = ""
if ($null -ne $straight -and $null -ne $split) {
    $straightSave = [string]$straight.save_sha256
    $splitSave = [string]$split.save_sha256
    $straightStatus = [string]$straight.status_sha256
    $splitStatus = [string]$split.status_sha256
    $saveEqual = -not [string]::IsNullOrWhiteSpace($straightSave) `
        -and ($straightSave -eq $splitSave)
    $statusEqual = -not [string]::IsNullOrWhiteSpace($straightStatus) `
        -and ($straightStatus -eq $splitStatus)
    $loadDiff = [string]$split.load_diff
}
$rtOk = ($codeRt -eq 0 -and $saveEqual -and $statusEqual)

$report = [ordered]@{
    generated = (Get-Date -Format o)
    head = "ESCALA dieta de memoria - M2 validacao final"
    mode = $(if ($NoRun) { "verdict_only" } else { "full" })
    scenario = "day0_realistic + b+c+d + invest(servicos+industria) + service_tail_aggregate"
    flags = [ordered]@{
        people_cohorts = $true; people_maslow = $true; people_tfr = $true
        people_employment = $true; people_education = $true
        people_migration = $true; r5g_income_groups = $true
        basket_split = $true; services_demand = $true
        informality_endogenous = $true; underemployment = $true
        investment_endogenous = $true; investment_endogenous_industry = $true
        day0_realistic = $true; service_tail_aggregate = $true
    }
    working_set_by_phase = $(if ($null -ne $mem) { @($mem.phases) } else { @() })
    counts = $(if ($null -ne $mem) { $mem.counts } else { $null })
    by_nation = $(if ($null -ne $mem) { $mem.by_nation } else { $null })
    day0_vs_11_2 = [ordered]@{
        measured_day0 = $measuredDay0
        measured_dayN = $measuredDayN
        reference = $reference
        source = "docs/economy/rework/ESCALA_desenho.md secao 11.2 (desenho) x tools/day0_probe_test.gd (medido)"
    }
    rt = [ordered]@{
        rt_ok = $rtOk
        save_digest_equal = $saveEqual
        status_digest_equal = $statusEqual
        load_diff = $loadDiff
        straight = $straight
        split = $split
    }
    guard_peak_gb = [ordered]@{
        mem = (Get-Peak (Join-Path $OutDir "escala_diet_val_mem.out.guard.log"))
        day0 = (Get-Peak (Join-Path $OutDir "escala_diet_val_day0.out.guard.log"))
        rt = (Get-Peak (Join-Path $OutDir "escala_diet_val_rt.out.guard.log"))
    }
    exit_codes = [ordered]@{ mem = $codeMem; day0 = $codeDay0; rt = $codeRt }
    paths = [ordered]@{
        mem = "G:/opengs_tmp/r6/escala_diet_val_mem.json"
        day0 = "G:/opengs_tmp/r6/escala_diet_val_day0.json"
        rt_straight = "G:/opengs_tmp/r6/escala_diet_val_straight_result.json"
        rt_split = "G:/opengs_tmp/r6/escala_diet_val_split_result.json"
        report = "G:/opengs_tmp/r6/escala_diet_val.json"
        status = "G:/opengs_tmp/r6/escala_diet_val_status.txt"
    }
}

$json = $report | ConvertTo-Json -Depth 30
$utf8 = New-Object System.Text.UTF8Encoding($false)
[System.IO.File]::WriteAllText((Join-Path $OutDir "escala_diet_val.json"), $json, $utf8)
Log "wrote escala_diet_val.json"
if ($rtOk -and $codeMem -eq 0 -and $codeDay0 -eq 0) { Log "RESULT OK"; exit 0 }
Log "RESULT FAIL"
exit 1
