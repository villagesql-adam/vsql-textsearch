/* Declarations for vts_porter.c. */

#ifndef VTS_THIRD_PARTY_PORTER_H
#define VTS_THIRD_PARTY_PORTER_H

#ifdef __cplusplus
extern "C" {
#endif

struct stemmer;
struct stemmer *vts_porter_create_stemmer(void);
void vts_porter_free_stemmer(struct stemmer *z);
/* Stems b[0..k] in place; returns the new last index. */
int vts_porter_stem(struct stemmer *z, char *b, int k);

#ifdef __cplusplus
}
#endif

#endif /* VTS_THIRD_PARTY_PORTER_H */
