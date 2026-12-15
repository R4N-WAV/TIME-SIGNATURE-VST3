W ?= ../work
K ?= ../4-UI-KIT
export PATH:=$(abspath $(W)/local/usr/bin):$(PATH)
CROSS=x86_64-w64-mingw32-
CCW=$(CROSS)g++-posix
FLAGS=-std=c++20 -O3 -I$(W) -DRELEASE -DUNICODE -D_UNICODE -DNOMINMAX -ffunction-sections -fdata-sections
SOURCES=$(addprefix pluginterfaces/base/,coreiids funknown ustring conststringtable) \
 $(addprefix base/source/,baseiids fbuffer fdebug fobject fstreamer fstring updatehandler) base/thread/source/flock \
 $(addprefix public.sdk/source/vst/,vstinitiids vstbus vstcomponentbase vstparameters vstsinglecomponenteffect) \
 public.sdk/source/common/commoniids public.sdk/source/common/pluginview public.sdk/source/main/pluginfactory public.sdk/source/main/dllmain
OBJ=$(addprefix $(W)/obj/,$(addsuffix .o,$(SOURCES)))
sdk: $(OBJ)
$(W)/obj/%.o: $(W)/%.cpp
	@mkdir -p $(@D)
	@$(CCW) $(FLAGS) -c $< -o $@
test:
	g++ -std=c++20 -O3 -Wall -Wextra tests/engine.cpp -o $(W)/check
	$(W)/check
$(W)/%.o: src/%.cpp src/Plugin.h src/Engine.h
	$(CCW) $(FLAGS) -I$(K)/generated -c $< -o $@
plugin: $(OBJ) $(W)/Plugin.o $(W)/Editor.o $(W)/resources.o
	$(CCW) -shared -static -s -Wl,--gc-sections $^ -o $(W)/Ringo.vst3 -lgdi32 -lgdiplus -lole32 -luuid -lwinmm -lshlwapi -lcomdlg32
$(W)/resources.o: src/resources.rc
	$(CROSS)windres --preprocessor=$(CROSS)gcc-posix --preprocessor-arg=-E --preprocessor-arg=-xc -i $< -o $@
host: $(OBJ) $(W)/obj/public.sdk/source/vst/hosting/parameterchanges.o $(W)/obj/public.sdk/source/common/memorystream.o
	$(CCW) $(FLAGS) -static tests/host.cpp $(filter %iids.o %funknown.o %memorystream.o %parameterchanges.o,$^) -o $(W)/host.exe -lole32 -lgdi32
$(W)/resources.o: $(wildcard assets/studio/*.png)
$(W)/Editor.o: src/Presets.h assets/studio/BarLayout.h
studio:
	bash tools/render.sh
measure:
	g++ -std=c++20 -O3 tests/measure.cpp -o $(W)/measure
	$(W)/measure $(INPUT)
.PHONY: studio sdk plugin test measure host
