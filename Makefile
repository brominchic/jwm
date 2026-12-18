.PHONY: all test demo sanitize clean
all:
	cmake -S . -B build -DBUILD_TESTING=ON -DCMAKE_BUILD_TYPE=Release
	cmake --build build --parallel 4
test: all
	cd build && ctest --output-on-failure
demo: all
	./build/jwm asm examples/checkout.asm -o build/checkout.jwb
	printf '3\n' | ./build/jwm run build/checkout.jwb
	./build/jwm run examples/graph.asm --gc-log --stats
sanitize:
	cmake -S . -B build-san -DJWM_SANITIZE=ON -DCMAKE_BUILD_TYPE=Debug
	cmake --build build-san --parallel 4
	cd build-san && ctest --output-on-failure
clean:
	cmake -E remove_directory build
	cmake -E remove_directory build-san
