#pragma once

#include "core/JSValue.h"

class BufferGeometry;

namespace GeometryCompressionUtils {

void compressNormals(BufferGeometry& geometry, const JSValue& encodeMethod = {});
void compressPositions(BufferGeometry& geometry);
void compressUvs(BufferGeometry& geometry);

void compressNormals(const JSValue& geometry, const JSValue& encodeMethod = {});
void compressPositions(const JSValue& geometry);
void compressUvs(const JSValue& geometry);

} // namespace GeometryCompressionUtils
