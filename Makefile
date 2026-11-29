.PHONY: all firmware test check
all: firmware test
firmware:
	sh tools/build.sh
test:
	mkdir -p build/host
	python3 tools/gains.py > build/host/gains.inc
	$(CC) -std=c11 -O2 -Wall -Wextra -Werror -Ifirmware/audio -Ibuild/host firmware/audio/raw.c tests/audio.c -lm -o build/host/audio
	build/host/audio
check: firmware test
	python3 tests/package.py
