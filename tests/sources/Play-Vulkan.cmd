@echo off
setlocal
pushd "%~dp0" || exit /b 1
for %%F in (GateRunVk.exe ReShade64.json ReShade64.dll ReShade.ini DLSS5IT-Game.addon64) do (
    if not exist "%%F" (
        echo Missing %%F in the Gate Run Vulkan test directory.
        popd
        exit /b 1
    )
)
set "VK_LAYER_PATH=%CD%"
set "VK_INSTANCE_LAYERS=VK_LAYER_reshade"
set "DLSS5IT_TEST_MAILBOX_FPS=58"
start "" "%CD%\GateRunVk.exe" --mailbox
popd
endlocal
