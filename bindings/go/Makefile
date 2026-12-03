include ../../config.mk
.PHONY: all clean test

all:
	go build -v ./...

clean:
	go clean -v ./...

test:
	go test -v -count=1 ./...
