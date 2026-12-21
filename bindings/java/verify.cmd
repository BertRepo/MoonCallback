@echo off
setlocal
if not defined JAVA_HOME exit /b 1
set "PATH=%JAVA_HOME%\bin;%PATH%"
pushd "%~dp0" || exit /b 1
for %%D in (build\classes build\lib build\test) do if not exist %%D mkdir %%D || goto fail
javac --release 8 -h build -d build\classes src\mooncallback\Queue.java || goto fail
jar cf build\lib\mooncallback.jar -C build/classes mooncallback/Queue.class -C build/classes mooncallback/Queue$Event.class -C build/classes mooncallback/Queue$Result.class || goto fail
cl /nologo /std:c11 /O2 /W4 /WX /MT /LD /Ibuild /I..\.. /I"%JAVA_HOME%\include" /I"%JAVA_HOME%\include\win32" /Fobuild\ queue_jni.c ..\..\mooncallback.c /Febuild\lib\mooncallback_jni.dll /link /implib:build\mooncallback_jni.lib || goto fail
javac --release 8 -cp build\lib\mooncallback.jar -d build\test test\Consumer.java || goto fail
java -Xcheck:jni -Djava.library.path=build\lib -cp "build\test;build\lib\mooncallback.jar" Consumer || goto fail
popd
exit /b 0
:fail
popd
exit /b 1
