#include "solar.h"

#include <math.h>

namespace solar {

bool sunTimesUtc(int dayOfYear, double latitude, double longitude, double& sunriseMinutes,
                 double& sunsetMinutes) {
  const double degrees = M_PI / 180.0;
  // Fractional year in radians, taken at noon.
  const double year = 2.0 * M_PI / 365.0 * (dayOfYear - 1);
  const double equationOfTime =
      229.18 * (0.000075 + 0.001868 * cos(year) - 0.032077 * sin(year) - 0.014615 * cos(2 * year) -
                0.040849 * sin(2 * year));
  const double declination = 0.006918 - 0.399912 * cos(year) + 0.070257 * sin(year) -
                             0.006758 * cos(2 * year) + 0.000907 * sin(2 * year) -
                             0.002697 * cos(3 * year) + 0.00148 * sin(3 * year);
  // 90.833 degrees: the sun's centre below the horizon, allowing for refraction and its radius.
  const double hourAngleCosine = cos(90.833 * degrees) / (cos(latitude * degrees) * cos(declination)) -
                                 tan(latitude * degrees) * tan(declination);
  if (hourAngleCosine < -1.0 || hourAngleCosine > 1.0) return false;
  const double hourAngle = acos(hourAngleCosine) / degrees;
  sunriseMinutes = 720.0 - 4.0 * (longitude + hourAngle) - equationOfTime;
  sunsetMinutes = 720.0 - 4.0 * (longitude - hourAngle) - equationOfTime;
  return true;
}

}  // namespace solar
