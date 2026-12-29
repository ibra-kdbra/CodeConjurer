#include "background.h"

background::Handle<int> submitInOtherFile(background::Pool& pool) {
    return pool.submit([] { return 5; });
}
