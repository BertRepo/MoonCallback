#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
: "${JAVA_HOME:=$(dirname "$(dirname "$(readlink -f "$(command -v javac)")")")}"
export PATH="$JAVA_HOME/bin:$PATH"
mkdir -p build/{classes,lib,test}
javac --release 8 -h build -d build/classes src/mooncallback/Queue.java
jar cf build/lib/mooncallback.jar -C build/classes mooncallback/Queue.class -C build/classes 'mooncallback/Queue$Event.class' -C build/classes 'mooncallback/Queue$Result.class'
"${CC:-cc}" -std=c11 -O2 -Wall -Wextra -Werror -fPIC -shared -pthread \
  -Ibuild -I../.. -I"$JAVA_HOME/include" -I"$JAVA_HOME/include/linux" \
  queue_jni.c ../../mooncallback.c -o build/lib/libmooncallback_jni.so
javac --release 8 -cp build/lib/mooncallback.jar -d build/test test/Consumer.java
java -Xcheck:jni -Djava.library.path=build/lib -cp build/test:build/lib/mooncallback.jar Consumer
