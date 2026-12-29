// All headers together, in two files of one program.
#include "background_errors.h"
#include "background_token.h"
#include "background_task.h"
#include "background_engine.h"
#include "background.h"

#include "background.h"

background::Handle<int> submitInOtherFile(background::Pool& pool);

int main() {
    background::Pool pool(1);
    return submitInOtherFile(pool).get() + pool.submit([] { return -5; }).get();
}
