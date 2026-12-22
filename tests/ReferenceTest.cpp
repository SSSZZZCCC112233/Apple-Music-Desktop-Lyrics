#include "Reference.h"
#include <iostream>
int main() {
    using namespace reference;
    if (lyricHeight(720, 30) != 470 || lyricHeight(720, 100) != 720 ||
        lyricHeight(300, 0) != 300)
        return 10;
    // Negative monitor coordinates and line at the very top of the clip.
    RECT bounds{-1500, 40, -500, 900}, area{-858, 120, -500, 848};
    auto crop = region(bounds, area, 1000, 860);
    if (crop.left != 660 || crop.top != 80 || crop.right != 955 || crop.bottom != 808)
        return 1;
    auto empty = region(bounds, area, 100, 100);
    if (empty.right != 0)
        return 2;
    unsigned pixels[60 * 40]{};
    for (int y = 8; y < 30; y++)
        for (int x = 0; x < 20; x++)
            pixels[y * 60 + x] = 0xffcccccc;
    if (contrast(pixels, 60, 50, 40, 0, 40) != 204)
        return 3;
    if (contrast(pixels, 60, 50, 40, 48, 80) != -1)
        return 4;
    LastSample last;
    if (last.at(20).row != -1)
        return 5;
    last.record(30, {7, 60, 200});
    if (last.at(1100).row != 7 || last.at(1400).row != -1)
        return 6;
    last.record(1500, {8, 60, 210});
    last.record(1530, {});
    if (last.at(1600).row != -1)
        return 7;
    last.record(2000, {5, 60, 180}, 12.25);
    if (last.at(5400,12.25).row!=5 || last.at(5400,13.5).row!=-1 ||
        last.at(9000,12.25).row!=-1 || last.at(5400).row!=-1)
        return 8;
    std::cout << "Reference region clipping verified\n";
}
