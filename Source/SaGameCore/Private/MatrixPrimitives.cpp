// Adapted from Almamu/gtasa-pc-matching, src/Game/Maths/Matrix.cpp,
// b9840f3f9d4783aeb12f178732f70dabe4159495 (GPL-3.0).
// Also consulted gta-reversed, source/game_sa/Core/Matrix.cpp,
// 7beed6d04dc4a113dcce06e096c1d432882896de, carrying this attribution:
/*
    Plugin-SDK file
    Authors: GTA Community. See more here
    https://github.com/DK22Pac/plugin-sdk
    Do not delete this comment block. Respect others' work!
*/
#include "MatrixPrimitives.h"
#include <cmath>

namespace sa {

// CMatrix::Detach, 0x59ACF0: release before clearing, leave owner unchanged.
void DetachMatrix(AttachedMatrix& matrix, const std::function<void(std::uint32_t)>& release) {
    if (matrix.attachment && matrix.owner != 0) release(*matrix.attachment);
    matrix.attachment.reset();
}

// CMatrix::UpdateMatrix, 0x59AD20: copy the vectors, preserve all metadata.
void UpdateMatrix(MatrixPayload& destination, const MatrixPayload& source) {
    destination.value = source.value;
}

// CMatrix::UpdateRwMatrix, 0x59AD70, including RwMatrixUpdate at 0x7F18A0.
void UpdateRwMatrix(const MatrixPayload& source, MatrixPayload& destination) {
    UpdateMatrix(destination, source);
    destination.metadata[0] &= 0xfffdfffcu;
}

// CMatrix::CopyOnlyMatrix, 0x59ADD0: all four metadata words are copied too.
void CopyOnlyMatrix(MatrixPayload& destination, const MatrixPayload& source) {
    destination = source;
}

// CMatrix::SetUnity, 0x59AE70 (1.0 US trampoline at 0x401BBB).
void SetMatrixUnity(MatrixPayload& matrix) {
    ResetMatrixOrientation(matrix);
    matrix.value.position = {0.0f, 0.0f, 0.0f};
}

// CMatrix::ResetOrientation, 0x59AEA0: preserve translation and metadata.
void ResetMatrixOrientation(MatrixPayload& matrix) {
    matrix.value.right = {1.0f, 0.0f, 0.0f};
    matrix.value.forward = {0.0f, 1.0f, 0.0f};
    matrix.value.up = {0.0f, 0.0f, 1.0f};
}

// CMatrix::SetScale(float), 0x59AED0.
void SetMatrixScale(MatrixPayload& matrix, float scale) {
    SetMatrixScale(matrix, scale, scale, scale);
}

// CMatrix::SetScale(float,float,float), 0x59AF00.
void SetMatrixScale(MatrixPayload& matrix, float x, float y, float z) {
    matrix.value.right = {x, 0.0f, 0.0f};
    matrix.value.forward = {0.0f, y, 0.0f};
    matrix.value.up = {0.0f, 0.0f, z};
    matrix.value.position = {0.0f, 0.0f, 0.0f};
}

// CMatrix::SetTranslateOnly, 0x59AF80: preserve orientation and metadata.
void SetMatrixTranslateOnly(MatrixPayload& matrix, float x, float y, float z) {
    matrix.value.position = {x, y, z};
}

// CMatrix::SetRotateYOnly, 0x59AFE0: FSIN/FCOS then float stores, no arithmetic.
void SetMatrixRotateYOnly(MatrixPayload& matrix, float angle) {
    const float cosine = static_cast<float>(std::cos(static_cast<double>(angle)));
    const float sine = static_cast<float>(std::sin(static_cast<double>(angle)));
    matrix.value.right = {cosine, 0.0f, -sine};
    matrix.value.forward = {0.0f, 1.0f, 0.0f};
    matrix.value.up = {sine, 0.0f, cosine};
}

}
