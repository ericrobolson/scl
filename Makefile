.PHONY: build test clean run run-debug run-release cross

build:
	@zig build

test:
	@zig build test

clean:
	@rm -rf zig-out .zig-cache

run:
	@zig build -Doptimize=ReleaseSafe
	@zig-out/bin/scl

run-debug:
	@zig build
	@zig-out/bin/scl

run-release:
	@zig build -Doptimize=ReleaseFast
	@zig-out/bin/scl

cross:
	@zig build cross -Doptimize=ReleaseFast
