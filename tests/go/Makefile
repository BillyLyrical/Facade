.PHONY: all test clean

all: test

test:
	LD_LIBRARY_PATH=$(HOME)/.masque/lib:$(HOME)/dev/nng/build go test -v -count=1 -timeout 30s .

clean:
