gles3_test: thử shader và instancing trên OpenGL ES 3 / WebGL 2.

Mỗi dòng vẽ cùng một hình hai lần: bên trái dùng tính năng cần thử, bên phải vẽ theo cách thường.
App tự đọc màu hai bên, so sánh và ghi ĐẠT, LỖI hoặc BỎ QUA. Mất khoảng 3 giây.

Android, chạy trong platform/android:
  ./gradlew.bat :App:processPluginsNoDownload :App:assembleDebug -PcoronaSrcDir="D:/corona_s2d/gles3_test"
  adb logcat -d | findstr "GLES3"

HTML5: build bằng template trong html5_plugin_test, kết quả nằm trên màn hình và trong console.

Thử lại với ES 2 / WebGL 1: bỏ chú thích các dòng backend trong build.settings.
"BỎ QUA" ở hai mục "Instance theo ID" là bình thường khi chạy WebGL 1.
