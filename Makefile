W := build
.DEFAULT_GOAL := plugin
.PHONY: plugin host test installer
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
	$(CCW) $(FLAGS) -Iassets/studio -c $< -o $@
plugin: $(OBJ) $(W)/Plugin.o $(W)/Editor.o $(W)/resources.o
	$(CCW) -shared -static -s -Wl,--gc-sections $^ -o $(W)/Ringo.vst3 -lgdi32 -lgdiplus -lole32 -luuid -lwinmm -lshlwapi -lcomdlg32
$(W)/resources.o: src/resources.rc
	$(CROSS)windres --preprocessor=$(CROSS)gcc-posix --preprocessor-arg=-E --preprocessor-arg=-xc -i $< -o $@
host: $(OBJ) $(W)/obj/public.sdk/source/vst/hosting/parameterchanges.o $(W)/obj/public.sdk/source/common/memorystream.o
	$(CCW) $(FLAGS) -static tests/host.cpp $(filter %iids.o %funknown.o %memorystream.o %parameterchanges.o,$^) -o $(W)/host.exe -lole32 -lgdi32
$(W)/resources.o: $(wildcard assets/studio/*.png assets/fonts/*.ttf) assets/Expanded.ttf
$(W)/Editor.o: src/Presets.h assets/studio/BarLayout.h assets/studio/TopBarTokens.h
studio:
	bash tools/render.sh
measure:
	g++ -std=c++20 -O3 tests/measure.cpp -o $(W)/measure
	$(W)/measure $(INPUT)
.PHONY: studio sdk plugin test measure host

installer: plugin
	mkdir -p dist build/package/Ringo.vst3/Contents/x86_64-win
	cp build/Ringo.vst3 build/package/Ringo.vst3/Contents/x86_64-win/
	cp -r licenses build/package/
	makensis -V2 -DVERSION=1.0.0-beta.2 -DPAYLOAD="$(CURDIR)/build/package" -DOUTPUT="$(CURDIR)/dist/Ringo-1.0.0-beta.2-win-x64-setup.exe" installer/Ringo.nsi
