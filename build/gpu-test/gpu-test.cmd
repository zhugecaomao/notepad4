@ECHO OFF
@rem Startup timing for different Direct2D / Direct3D adapters.
@rem gpu-test.cmd           run all modes twice, windows close by themselves, takes about 3 minutes
@rem gpu-test.cmd <mode>    run one mode and keep the window open
SETLOCAL ENABLEEXTENSIONS
CD /D "%~dp0"
IF NOT "%~1" == "" (
    SET "NP4_GPU_TEST=%~1"
    SET "NP4_GPU_TEST_EXIT="
    START "" Notepad4.exe
    EXIT /B
)
SET "NP4_GPU_TEST_EXIT=1"
IF EXIST gpu-test.log DEL gpu-test.log
FOR %%M IN (hwnd-default hwnd-software d3d-default d3d-minpower d3d-highperf d3d-warp hwnd-default hwnd-software d3d-default d3d-minpower d3d-highperf d3d-warp) DO CALL :RunOne %%M
ECHO.
ECHO Done, results are in "%CD%\gpu-test.log"
PAUSE
EXIT /B

:RunOne
@rem wait for the discrete GPU to go to sleep again
ECHO %1: waiting 12 seconds, please don't use other programs...
PING -n 13 127.0.0.1 >NUL
SET "NP4_GPU_TEST=%1"
START "" /WAIT Notepad4.exe
EXIT /B
