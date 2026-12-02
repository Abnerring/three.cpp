#pragma once

#include "core/JSValue.h"

namespace MaterialXArchive {
bool isZipBuffer(const JSValue& data);
JSValue readMtlxArchive(const JSValue& data);
JSValue createArchiveResolver(const JSValue& files);
}
