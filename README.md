# C/Invoke: A library for invoking C functions at runtime

This is a fork of the [original C/Invoke project](http://www.nongnu.org/cinvoke/) by Will Weisser.

The following changes have been made:
* Drop compatibility with Lua 5.1; add compatibility with Lua 5.2/5.3/5.4
* Add support for ARM targets (non-VFP variants only, so armv6)

To build and install the library:

```sh
perl configure.pl --prefix=/usr/local
make
make install
```

Or for cross-compiling:
```sh
perl configure.pl --prefix=$(pwd) --toolchain_prefix=/path/to/arm-something-linux-gnueabi- --include=/path/to/target/include
make
```

The language bindings in the bindings/ directory must be built separately.
