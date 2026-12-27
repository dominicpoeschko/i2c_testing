# The two faces this firmware carries (fonts/ for the bitmap one, the system's TTF for the other). Printable ASCII only;
# every extra glyph is flash spent on nothing. Sets I2C_TESTING_FONTS in the caller's scope for mcufont_add_library().
function(i2c_testing_fonts)

    # 6 x 12 Terminus (fonts/ter-u12n.bdf, SIL OFL): labels, units, the wide panel's three rows and the small panel's
    # label. A bitmap face: on a one-bit panel a 10 px outline face thresholded at one half lost strokes (DejaVu Sans 10
    # broke its M, R, %, w -- host renders, 2026-09-15), and no hinted TrueType render at that size was even. Its 12 px
    # cell holds 2 px of descender under a 10 px ascent, so three rows at a 10 px pitch fill the 32 px panel exactly
    # (Pages::RowY) and 21 characters fill its width.
    mcufont_generate(
        oled_font_small
        FONT
        fonts/ter-u12n.bdf
        SIZE
        12
        ITERATIONS
        5
        RANGES
        32-126)

    # 20 px bold: the one big reading on the 128 x 32 panel.
    mcufont_generate(
        oled_font_big
        FONT
        DejaVuSans-Bold.ttf
        SIZE
        20
        ITERATIONS
        5
        RANGES
        32-126)

    set(I2C_TESTING_FONTS
        oled_font_small oled_font_big
        PARENT_SCOPE)
endfunction()
