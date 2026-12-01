/* Martin Porter's reference stemmer (porter.c, unchanged) with its external
   names prefixed, so that a library loaded into a server exports no
   generic "stem" symbol. */

#define create_stemmer vts_porter_create_stemmer
#define free_stemmer vts_porter_free_stemmer
#define stem vts_porter_stem

#include "porter.c"
