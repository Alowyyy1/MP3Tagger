@echo off
echo Compiling MP3Tagger...
g++ -O3 -mwindows -o MP3Tagger.exe beautiful_tagger.cpp -lgdi32 -lcomdlg32 -lole32 -lgdiplus
if %errorlevel% neq 0 (
    echo Compilation failed!
    pause
    exit /b %errorlevel%
)
echo Compilation successful! MP3Tagger.exe created.
pause
