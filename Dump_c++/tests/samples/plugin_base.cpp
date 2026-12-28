#include "plugin_base.h"

Plugin::~Plugin() {}
int Plugin::start() { return 1; }
int Plugin::stop() const { return 2; }
void Shared::share() { state = 1; }
int Shared::stop() const { return 3; }
