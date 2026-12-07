CC      := gcc
WINDRES := windres

TARGET  := LSN.exe
SRCS    := src/crt_min.c src/main.c src/desktop.c src/note.c src/markdown.c src/storage.c
RES_SRC := res/lsn.rc
RES_OBJ := build/lsn.res.o

CFLAGS  := -std=c11 -Wall -Wextra -Werror -Os -flto -fno-ident -municode \
           -ffunction-sections -fdata-sections -D_WIN32_WINNT=0x0A00 -DWINVER=0x0A00
LDFLAGS := -s -flto -nostdlib -mwindows -Wl,-e,LsnEntry \
           -Wl,--gc-sections -Wl,--nxcompat -Wl,--dynamicbase -Wl,--high-entropy-va
LIBS    := -lkernel32 -luser32 -lgdi32 -lshell32 -lcomctl32 -ladvapi32 -lgcc

.PHONY: all clean test installer

all: $(TARGET)

build:
	@if not exist build mkdir build

$(RES_OBJ): $(RES_SRC) res/lsn.ico res/lsn.manifest | build
	$(WINDRES) -I res $(RES_SRC) -O coff -o $(RES_OBJ)

$(TARGET): $(SRCS) src/lsn.h $(RES_OBJ)
	$(CC) $(CFLAGS) $(SRCS) $(RES_OBJ) $(LDFLAGS) -o $(TARGET) $(LIBS)

test: build
	$(CC) -std=c11 -Wall -Wextra -Werror -O2 -municode -D_WIN32_WINNT=0x0A00 -DWINVER=0x0A00 \
		tests/test_lsn.c src/storage.c src/markdown.c src/note.c src/desktop.c \
		-DLSN_TEST_BUILD -o build/test_lsn.exe \
		-luser32 -lgdi32 -lshell32 -lcomctl32 -ladvapi32
	build\test_lsn.exe

dist:
	@if not exist dist mkdir dist

installer: $(TARGET) | build dist
	$(WINDRES) -I installer -I res installer/installer.rc -O coff -o build/installer.res.o
	$(CC) -std=c11 -Wall -Wextra -Werror -Os -s -municode -mwindows \
		-D_WIN32_WINNT=0x0A00 -DWINVER=0x0A00 \
		installer/installer.c build/installer.res.o \
		-Wl,--nxcompat -Wl,--dynamicbase -Wl,--high-entropy-va \
		-o dist/LSN-Setup-1.0.0.exe \
		-lkernel32 -luser32 -lgdi32 -lshell32 -lcomctl32 -ladvapi32 -lole32 -luuid

clean:
	@if exist build rmdir /s /q build
	@if exist dist rmdir /s /q dist
	@if exist $(TARGET) del /f /q $(TARGET)
