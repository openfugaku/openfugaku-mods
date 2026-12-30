#ifndef RECIPES_RECEIVE_FIELDS_H
#define RECIPES_RECEIVE_FIELDS_H

/* RECEIVE BY SOUND: the acoustic receiver's TLV field list (acoustic SPEC
 * section 4) decoded into the recipe file model, and the rows a review
 * shows. This half has no camera or card dependency: the file model is
 * lib/settings' generated recipe codec, so it builds on the host too. */

#include <stdint.h>

/* Decodes `payload` into the recipe file model and keeps its review rows.
 * 0 on success; -22 when it is not a SPEC v1 field list or names no field
 * this camera's table holds. */
int recipes_receive_fields_decode(const uint8_t *payload, unsigned int length);

/* A recipe JSON document into the model and its review rows: the fields
 * its keys name. 0 on success; -22 when it is not a recipe document or
 * names no field this table holds. */
int recipes_receive_fields_decode_document(const char *document, int length);

/* The reviewed model parsed from `document`, keeping the named fields the
 * field decode set: the rows again, from the parsed model. */
int recipes_receive_fields_rows_from_document(const char *document, int length);

/* The decoded model as the JSON document a .JSN recipe file holds. `flat`
 * leaves out the tone channels' half steps and COLOR beyond +-2, which need
 * the tone-steps mod (a receiver skips what the camera cannot apply). */
int recipes_receive_fields_document(char *out, unsigned int capacity);
int recipes_receive_fields_document_flat(char *out, unsigned int capacity);

/* The review: the payload's name, and one label and value per named field,
 * in SPEC order. */
const char *recipes_receive_fields_name(void);
unsigned int recipes_receive_fields_rows(void);
int recipes_receive_fields_row(unsigned int index, char *label, unsigned int label_capacity,
                               char *value, unsigned int value_capacity);

/* The table's struct recipe target for a field (SPEC id) and wire value:
 * the recipe key it reaches and its readable value. 0 for a field that is
 * not a struct recipe value (a film, a text, a custom setting). */
int recipes_receive_fields_value(unsigned char id, int wire, int *key, int *value);

/* The body's own check for a field's value (recipes/receive.c implements it
 * from the camera's vocabulary); weak, so the host check answers for itself. */
int recipes_receive_fields_body_accepts(unsigned char id, int wire) __attribute__((weak));

#endif
