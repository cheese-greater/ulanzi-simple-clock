#pragma once
// Sunrise and sunset from latitude and longitude (NOAA's approximation, good to
// about a minute). No Arduino code here, so it can be tested on a PC.

namespace solar {

// Sunrise and sunset for a day of the year (1-366), in minutes after midnight UTC.
// Sunset can come out above 1440 when it falls after midnight UTC, as it does in
// the Americas. Longitude is negative west of Greenwich. Returns false on days the
// sun never rises or never sets (polar latitudes).
bool sunTimesUtc(int dayOfYear, double latitude, double longitude, double& sunriseMinutes,
                 double& sunsetMinutes);

}  // namespace solar
