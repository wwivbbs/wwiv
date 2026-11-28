@rem **************************************************************************
@rem WWIV Build Script.
@rem
@rem Required Variables:
@rem WORKSPACE - git root directory
@rem BUILD_NUMBER - Jenkins Build number
@rem
@rem Installed Software:
@rem   7-Zip [C:\Program Files\7-Zip\7z.exe]
@rem   Visual Studio [C:\Program Files (x86)\Microsoft Visual Studio\VER]
@rem   cmake [in PATH, set by vcvarsall.bat]
@rem 
@rem **************************************************************************

setlocal
set ZIP_EXE="C:\Program Files\7-Zip\7z.exe"

@echo =============================================================================
@echo Workspace:                 %WORKSPACE% 
@echo WWIV_ARCHitecture:         %WWIV_ARCH%
@echo WWIV_DISTRO:               %WWIV_DISTRO%
@echo WWIV Release:              %WWIV_RELEASE%        
@echo Build Number:              %BUILD_NUMBER%
@echo CMAKE_BINARY_DIR:          %CMAKE_BINARY_DIR%
@echo WWIV_RELEASE_ARCHIVE_FILE: %WWIV_RELEASE_ARCHIVE_FILE%
@echo Release Dir:               %WWIV_RELEASE_DIR%
@echo Visual Studio Shell:       %VCVARS_ALL%
@echo WindowsSdkVerBinPath       %WindowsSdkVerBinPath%
@echo WindowsLibPath             %WindowsLibPath%
@echo INCLUDE                    %INCLUDE%
@echo =============================================================================

mkdir "%CMAKE_BINARY_DIR%"

cd "%WORKSPACE%"
mkdir "%WWIV_RELEASE_DIR%"

echo * Building WWIV
cd "%CMAKE_BINARY_DIR%"
@rem Off unless the caller turns it on (the GitHub release workflow does).
if not defined WWIV_USE_COMPILER_CACHE set WWIV_USE_COMPILER_CACHE=OFF

cmake -G "Ninja" -DCMAKE_BUILD_TYPE=Release ^
    -DWWIV_RELEASE=%WWIV_RELEASE% ^
    -DWWIV_ARCH=%WWIV_ARCH%  ^
    -DWWIV_BUILD_NUMBER=%BUILD_NUMBER% ^
    -DWWIV_DISTRO=%WWIV_DISTRO% ^
    -DWWIV_INSTALL=ON ^
    -DWWIV_ZIP_INSTALL_FILES=ON ^
    -DWWIV_USE_COMPILER_CACHE=%WWIV_USE_COMPILER_CACHE% ^
    -DWWIV_USE_FAST_LINKER=OFF ^
    %WORKSPACE% || exit /b

cmake --build . --config Release || exit /b

@echo =============================================================================
@echo                           **** RUNNING TESTS ****
@echo =============================================================================
ctest -j8 --no-compress-output --output-on-failure -T Test 

echo * Creating release Archive: %WWIV_RELEASE_ARCHIVE_FILE%
cpack -G ZIP || exit /b 

cd %WORKSPACE%
copy /y/v "%CMAKE_BINARY_DIR%\%WWIV_RELEASE_ARCHIVE_FILE%" "%WORKSPACE%\%WWIV_RELEASE_ARCHIVE_FILE%"

echo **** SUCCESS ****
echo ** Archive File: "%WORKSPACE%\%WWIV_RELEASE_ARCHIVE_FILE%"
echo ** Archive contents:
%ZIP_EXE% l %WORKSPACE%\%WWIV_RELEASE_ARCHIVE_FILE%
endlocal
