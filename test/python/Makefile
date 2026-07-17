.PHONY: test clean

test:
	PYTHONPATH=../../bindings/python LD_LIBRARY_PATH=../../masque/lib \
		python3 test_bind.py

clean:
	rm -rf __pycache__
