// Only for a build with AddressSanitizer: loaded before the example programs, so that no library is unloaded.
// GLFW unloads the OpenGL driver at the end. Memory that the driver keeps for the whole program then has no owner
// any more and is reported as a leak of the example. With the driver still there, only real leaks are left.
int dlclose(void* library) {
  (void)library;
  return 0;
}
