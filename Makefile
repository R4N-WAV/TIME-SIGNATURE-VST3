W := build
.DEFAULT_GOAL := plugin
# One version source: src/Version.h
VERSION := $(shell sed -n 's/^\#define RINGO_VERSION "\(.*\)"/\1/p' src/Version.h)
VERSION_DOTTED := $(shell sed -n 's/^\#define RINGO_VERSION_DOTTED "\(.*\)"/\1/p' src/Version.h)
CROSS=x86_64-w64-mingw32-
CCW=$(CROSS)g++-posix
FLAGS=-std=c++20 -O3 -I$(W) -DRELEASE -DUNICODE -D_UNICODE -DNOMINMAX -ffunction-sections -fdata-sections
SOURCES=$(addprefix pluginterfaces/base/,coreiids funknown ustring conststringtable) \
 $(addprefix base/source/,baseiids fbuffer fdebug fobject fstreamer fstring updatehandler) base/thread/source/flock \
 $(addprefix public.sdk/source/vst/,vstinitiids vstbus vstcomponentbase vstparameters vstsinglecomponenteffect) \
 public.sdk/source/common/commoniids public.sdk/source/common/pluginview public.sdk/source/main/pluginfactory public.sdk/source/main/dllmain
OBJ=$(addprefix $(W)/obj/,$(addsuffix .o,$(SOURCES)))
ASSETS=$(wildcard assets/studio/*.png assets/fonts/*.ttf) assets/Expanded.ttf assets/brand/4_black.png
.PHONY: plugin host test test-engine test-beta3 test-beta4 test-layout installer studio measure probe listening study latency present sdk version
sdk: $(OBJ)
$(W)/obj/%.o: $(W)/%.cpp
	@mkdir -p $(@D)
	@$(CCW) $(FLAGS) -c $< -o $@
# Independent parts, so `make -j4 test` runs them side by side.
test: test-engine test-beta3 test-beta4 test-layout
test-engine:
	g++ -std=c++20 -O3 -Wall -Wextra tests/engine.cpp -o $(W)/check
	$(W)/check
test-beta3:
	g++ -std=c++20 -O2 -Wall -Wextra tests/beta3.cpp -o $(W)/beta3
	$(W)/beta3
test-beta4:
	g++ -std=c++20 -O2 -Wall -Wextra tests/beta4.cpp -o $(W)/beta4
	$(W)/beta4
test-layout:
	python3 tests/layout.py --manifest
probe:
	g++ -std=c++20 -O3 tests/probe.cpp -o $(W)/probe
	$(W)/probe $(OUTDIR)
$(W)/%.o: src/%.cpp src/Plugin.h src/Engine.h src/Legacy.h src/Version.h
	$(CCW) $(FLAGS) -Iassets/studio -c $< -o $@
plugin: $(OBJ) $(W)/Plugin.o $(W)/Editor.o $(W)/resources.o
	$(CCW) -shared -static -Wl,--gc-sections $^ -o $(W)/Ringo-symbols.vst3 -lgdi32 -lgdiplus -lole32 -luuid -lwinmm -lshlwapi -lcomdlg32 -lshell32
	$(CROSS)strip --strip-all -o $(W)/Ringo.vst3 $(W)/Ringo-symbols.vst3
$(W)/resources.o: src/resources.rc src/Version.h $(ASSETS)
	$(CROSS)windres --preprocessor=$(CROSS)gcc-posix --preprocessor-arg=-E --preprocessor-arg=-xc -Isrc -i $< -o $@
host: $(OBJ) $(W)/obj/public.sdk/source/vst/hosting/parameterchanges.o $(W)/obj/public.sdk/source/common/memorystream.o
	$(CCW) $(FLAGS) -Isrc -static tests/host.cpp $(filter %iids.o %funknown.o %memorystream.o %parameterchanges.o,$^) -o $(W)/host.exe -lole32 -luuid -lgdi32 -lversion -lpsapi -lshell32 -lwinmm
$(W)/Editor.o: src/Presets.h src/Layout.h assets/studio/BarLayout.h assets/studio/TopBarTokens.h assets/studio/PresetMenuTokens.h src/Surface.h
src/Layout.h assets/studio/face.json: tools/manifest.py
	python3 tools/manifest.py
studio:
	bash tools/render.sh
measure:
	g++ -std=c++20 -O3 tests/measure.cpp -o $(W)/measure
	$(W)/measure $(INPUT)
# Comparisons behind docs/beta4: not gates.
study:
	g++ -std=c++20 -O3 tests/study.cpp -o $(W)/study
	$(W)/study
listening:
	g++ -std=c++20 -O3 tests/listening.cpp -o $(W)/listening
	$(W)/listening $(W)/listening-pack
latency:
	python3 tests/latency.py
present:
	$(CCW) -std=c++20 -O2 -static tests/present.cpp -o $(W)/present.exe -lgdi32
	$(CCW) -std=c++20 -O2 -static tests/outlines.cpp -o $(W)/outlines.exe -lgdiplus -lgdi32 -lole32
version:
	@echo $(VERSION) $(VERSION_DOTTED)

installer: plugin
	rm -rf build/package && mkdir -p dist build/package/Ringo.vst3/Contents/x86_64-win
	cp build/Ringo.vst3 build/package/Ringo.vst3/Contents/x86_64-win/
	cp -r licenses build/package/
	makensis -V2 -DVERSION=$(VERSION) -DVERSION_DOTTED=$(VERSION_DOTTED) -DPAYLOAD="$(CURDIR)/build/package" -DOUTPUT="$(CURDIR)/dist/Ringo-$(VERSION)-win-x64-setup.exe" installer/Ringo.nsi
