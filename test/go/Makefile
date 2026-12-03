include ../../config.mk
.PHONY: all test clean

all: test

test:
	LD_LIBRARY_PATH=$(HOME)/.facade/lib:$(HOME)/dev/nng/build go test -v -count=1 -timeout 30s .

clean:
