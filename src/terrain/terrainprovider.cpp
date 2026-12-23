#include "terrainprovider.h"

#include <cmath>

namespace Terrain3D {

bool GeographicBounds::isValid() const
{
    return std::isfinite(westLongitude) && std::isfinite(eastLongitude) &&
           std::isfinite(southLatitude) && std::isfinite(northLatitude) &&
           westLongitude >= -180.0 && westLongitude <= 180.0 &&
           eastLongitude >= -180.0 && eastLongitude <= 180.0 &&
           southLatitude >= -90.0 && southLatitude <= 90.0 &&
           northLatitude >= -90.0 && northLatitude <= 90.0 &&
           southLatitude <= northLatitude;
}

} // namespace Terrain3D
