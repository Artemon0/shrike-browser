cd /d "C:\Users\Artem.DESKTOP-1QP56UT\Desktop\kestrel-browser"
call "D:\VisualStudio2026\VC\Auxiliary\Build\vcvarsall.bat" x64
if not exist build mkdir build
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DUSE_SANDBOX=OFF
cmake --build build --target shrike
