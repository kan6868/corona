app/          Tu chup tung canh bang OpenGL, roi bang Vulkan, roi dem so pixel lech.
              1. Mo app bang Simulator. No chup bang OpenGL truoc.
              2. Khi Simulator hoi co chay lai khong, bam OK (hoac Ctrl+R). No chup bang Vulkan va so anh.
              3. Man hinh ket qua hien cac canh lech nhat, bao-cao.html mo trong trinh duyet.
              Anh nam trong Project Sandbox (File > Show Project Sandbox): gl-*.png, vk-*.png, ket-qua.png.
              Cham vao man hinh ket qua de chay lai tu OpenGL. Doi may ao hoac muc zoom thi app tu chup lai OpenGL.
              Muon xem cham tung canh: dat VIEW = true trong main.lua.
              backend.txt do app ghi ra, xoa duoc. Android theo build.settings va chi chup, khong tu doi backend.
linux/run.sh  Chay mot app bang OpenGL va Vulkan tren Linux hoac CI khong co card do hoa, roi so tung khung hinh:
              bash linux/run.sh <thu muc build> app
              bash linux/run.sh <thu muc build> linux/apps/fuzz 2      (so cuoi: hat giong ngau nhien)
              LAYERS=VK_LAYER_KHRONOS_validation bash ...              (kem kiem tra hop le)

Android       app/AndroidResources/corona.gradle bat co -Psolar2dVulkan=true, nen khong can go co nay. Tu platform\android:
              gradlew.bat :App:processPluginsNoDownload :App:assembleDebug -PcoronaSrcDir=D:/corona_s2d/vulkan_test/app
              Buoc processPluginsNoDownload dua build.settings vao manifest. Thieu no thi app chay bang OpenGL.
              No ghi de platform/android/app/src/main/AndroidManifest.xml va strings.xml, dung commit hai file nay.
              File nay chi co tac dung khi engine duoc build tu source cung app. Build bang Simulator thi dung Corona.aar
              co san, nen phai build Corona.aar do voi -Psolar2dVulkan=true truoc.
