param([string]$Output = "$PSScriptRoot\asus-probe.json")
$ErrorActionPreference = 'Stop'
$report = [ordered]@{ board = $null; instances = @(); policies = @(); error = $null }
try {
    $report.board = Get-CimInstance Win32_BaseBoard | Select-Object Manufacturer, Product
    $instances = @(Get-CimInstance -Namespace root/wmi -ClassName ASUSManagement)
    $report.instances = @($instances | Select-Object InstanceName, Active)
    foreach ($instance in $instances) {
        foreach ($fan in 0..7) {
            try {
                $policy = Invoke-CimMethod -InputObject $instance -MethodName GetFanPolicy -Arguments @{ FanType = [byte]$fan }
                $report.policies += [ordered]@{ fan = $fan; result = ($policy | Select-Object * -ExcludeProperty PSComputerName, CimClass, CimInstanceProperties, CimSystemProperties) }
            } catch {
                $report.policies += [ordered]@{ fan = $fan; error = $_.Exception.Message }
            }
        }
    }
} catch { $report.error = $_.Exception.Message }
$report | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath $Output -Encoding UTF8
