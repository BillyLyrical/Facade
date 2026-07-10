.PHONY: all test clean

all: test_gobind

test_gobind: test_gobind.go
	go build -o $@ .

test: test_gobind
	LD_LIBRARY_PATH=$(HOME)/.masque/lib ./test_gobind

clean:
	rm -f test_gobind
