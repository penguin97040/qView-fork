#ifndef WALLPAPER_H
#define WALLPAPER_H

#include <QString>

namespace Wallpaper {

// Returns the path of a file that Windows can use as the wallpaper for the given image. This is
// either the image itself or a PNG copy saved in outputDir. Vector images are rendered so that
// their longer side is vectorSize pixels. Returns an empty string on failure.
QString prepare(const QString &imagePath, const QString &outputDir, int vectorSize = 3840);

} // namespace Wallpaper

#endif // WALLPAPER_H
