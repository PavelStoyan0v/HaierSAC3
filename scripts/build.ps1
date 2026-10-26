param([switch]$Bootstrap,[string]$Python='python')
$ErrorActionPreference='Stop'
$taskRoot=Split-Path $PSScriptRoot -Parent
Set-Location $taskRoot
$env:IDF_PATH=Join-Path $taskRoot '.sdk/esp-idf'
$env:IDF_TOOLS_PATH=Join-Path $taskRoot '.tools/idf'
function Run-Checked([string]$Program,[string[]]$Arguments) {
    & $Program @Arguments
    if($LASTEXITCODE -ne 0) { throw "Command failed: $Program (exit $LASTEXITCODE)" }
}
if($Bootstrap) {
    if(!(Test-Path "$env:IDF_PATH/.git")) {
        Run-Checked git @('clone','--depth','1','--branch','v5.4.1','https://github.com/espressif/esp-idf.git',$env:IDF_PATH)
    }
    Run-Checked $Python @('scripts/check_sdk.py')
    Run-Checked git @('-C',$env:IDF_PATH,'submodule','update','--init','--recursive','--depth','1','--jobs','8')
    Run-Checked $Python @("$env:IDF_PATH/tools/idf_tools.py",'install','--targets','esp32c3')
    Run-Checked $Python @("$env:IDF_PATH/tools/idf_tools.py",'install-python-env')
}
# idf_tools emits PATH and SDK tool variables. No global installations are changed.
$exports=& $Python "$env:IDF_PATH/tools/idf_tools.py" export --format key-value
if($LASTEXITCODE -ne 0) { throw 'SDK tools unavailable; run with -Bootstrap' }
foreach($line in $exports) {
    if($line -match '^([A-Za-z_][A-Za-z0-9_]*)=(.*)$') {
        $value=$Matches[2].Replace('%PATH%',$env:PATH).Replace('$PATH',$env:PATH)
        [Environment]::SetEnvironmentVariable($Matches[1],$value,'Process')
    }
}
$env:IDF_PYTHON_ENV_PATH=Join-Path $env:IDF_TOOLS_PATH 'python_env/idf5.4_py3.11_env'
$taskPython=Join-Path $env:IDF_PYTHON_ENV_PATH 'Scripts/python.exe'
if(!(Test-Path $taskPython)) {
    $found=Get-ChildItem "$env:IDF_TOOLS_PATH/python_env/idf5.4*_env/Scripts/python.exe" | Select-Object -First 1
    if(!$found) { throw 'ESP-IDF Python environment missing' }
    $taskPython=$found.FullName
    $env:IDF_PYTHON_ENV_PATH=Split-Path (Split-Path $taskPython -Parent) -Parent
}
$env:PATH="$(Split-Path $taskPython -Parent);$env:PATH"
Run-Checked $taskPython @('scripts/check_sdk.py')
Run-Checked $taskPython @("$env:IDF_PATH/tools/idf.py",'build')
& $taskPython "$env:IDF_PATH/tools/idf.py" size | Tee-Object -FilePath build/size-report.txt
if($LASTEXITCODE -ne 0) { throw 'Size report failed' }
Run-Checked $taskPython @('scripts/export_firmware.py')
