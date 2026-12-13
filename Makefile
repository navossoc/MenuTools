# MenuTools NMake Makefile (Visual Studio 2022)
# Usage:
#   nmake                     (builds Release x86 + x64 + ARM64)
#   nmake CONFIG=Debug        (builds Debug x86 + x64 + ARM64)
#   nmake x86                 (builds Release x86 only)
#   nmake x64                 (builds Release x64 only)
#   nmake arm64               (builds Release ARM64 only)
#   nmake clean               (cleans all platforms for CONFIG)
#   nmake rebuild             (rebuilds all platforms for CONFIG)

!IFNDEF CONFIG
CONFIG=Release
!ENDIF

SLN=MenuTools.sln
MSBUILD=msbuild.exe
MSBUILD_FLAGS=/nologo /m /v:minimal /p:Configuration=$(CONFIG)

all: x86 x64 arm64

x86:
	@echo === Building MenuTools ($(CONFIG) ^| x86) ===
	$(MSBUILD) $(SLN) $(MSBUILD_FLAGS) /p:Platform=x86

x64:
	@echo === Building MenuTools ($(CONFIG) ^| x64) ===
	$(MSBUILD) $(SLN) $(MSBUILD_FLAGS) /p:Platform=x64

arm64:
	@echo === Building MenuTools ($(CONFIG) ^| ARM64) ===
	$(MSBUILD) $(SLN) $(MSBUILD_FLAGS) /p:Platform=ARM64

clean:
	@echo === Cleaning MenuTools ($(CONFIG)) ===
	$(MSBUILD) $(SLN) $(MSBUILD_FLAGS) /t:Clean /p:Platform=x86
	$(MSBUILD) $(SLN) $(MSBUILD_FLAGS) /t:Clean /p:Platform=x64
	$(MSBUILD) $(SLN) $(MSBUILD_FLAGS) /t:Clean /p:Platform=ARM64

rebuild: clean all
