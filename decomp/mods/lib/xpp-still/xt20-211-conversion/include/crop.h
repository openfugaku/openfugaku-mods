#ifndef FM_XT20_CONVERSION_CROP_H
#define FM_XT20_CONVERSION_CROP_H

struct FM_RawDevelopCrop;

/* Set (or NULL-clear) the crop request of the next RAW CONVERSION developments. */
void FM_Xt20Raw_setCrop(const struct FM_RawDevelopCrop *crop);

/* Set the straighten angle (half-degrees) of the next RAW CONVERSION
 * developments, and read the angle the conversion should rotate by. */
void FM_Xt20Raw_setStraighten(int half_degrees);
int FM_Xt20Raw_straighten(void);

/* Set the turn of the next RAW CONVERSION developments: left-right mirror of
 * the photo as viewed, then quarter turns clockwise (0..3); (0, 0) clears. */
void FM_Xt20Raw_setTurn(unsigned int quarter_turns_clockwise, int mirror);
unsigned int FM_Xt20Raw_turn(void);
int FM_Xt20Raw_mirror(void);
/* 1 when the viewed mirror is an up-down flip of the stored sensor plane. */
int FM_Xt20Raw_mirrorVertical(void);

/* 1 while a playback development encodes, with *width:*height the ratio the
 * developed JPEG keeps: the RAF's full 3:2, never REC's ASPECT RATIO. */
int FM_Xt20Raw_conversionRatio(unsigned short *width, unsigned short *height);

/* Exif orientation (1..8) of the selected RAF, recorded when stock parses its
 * header; defaults to 1. */
void FM_Xt20Raw_setSourceOrientation(unsigned int orientation);
unsigned int FM_Xt20Raw_sourceOrientation(void);

/* Optional capture capabilities linked into this card. */
int FM_Xt20Raw_hasToneHalf(void);

#endif
