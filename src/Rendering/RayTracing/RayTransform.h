#pragma once
#include <glm/glm.hpp>
#include <cmath>

namespace engine {
// Invertibility depends on relative conditioning, not the volume scale.
// Imported assets commonly have small node scales that remain fully invertible.
inline bool rayTransformInvertible(const glm::mat4& matrix){
    for(int c=0;c<4;++c)for(int r=0;r<4;++r)if(!std::isfinite(matrix[c][r]))return false;
    glm::dmat3 basis(matrix);
    for(int c=0;c<3;++c){double length=glm::length(basis[c]);if(!(length>0.0))return false;basis[c]/=length;}
    if(std::abs(glm::determinant(basis))<=1e-8)return false;
    // The existing ray and motion code uses float inverses. Reject transforms
    // that would actually produce nonfinite data in that representation.
    const auto inverse=glm::inverse(matrix);
    for(int c=0;c<4;++c)for(int r=0;r<4;++r)if(!std::isfinite(inverse[c][r]))return false;
    return true;
}
}
