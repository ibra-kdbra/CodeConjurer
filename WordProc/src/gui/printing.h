#pragma once

#include "pages.h"

class QPrinter;

namespace wordproc {

// Prepares a printer for the paper of the document.
void setUpPrinter(QPrinter &printer, const Document &document);

// Prints the pages that the printer has been told to print. Returns the reason of an error, or
// nothing.
QString printPages(const Pages &pages, QPrinter &printer);

} // namespace wordproc
