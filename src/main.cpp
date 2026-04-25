#include "app/App.h"

#include <windows.h>

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
  snipr::App app(instance);
  return app.Run();
}
