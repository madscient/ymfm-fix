// For every chip class, the number of values in output_data next to OUTPUTS, the
// number of outputs the chip advertises (upstream pull request #69). A host that
// sizes its buffers or loops by OUTPUTS expects the two to agree.
//
// usage: outputs_check
// Exit code 1 if any class differs.
#include <cstdint>
#include <cstdio>
#include "ymfm_misc.h"
#include "ymfm_opl.h"
#include "ymfm_opm.h"
#include "ymfm_opn.h"
#include "ymfm_opq.h"
#include "ymfm_opx.h"
#include "ymfm_opz.h"

template<class Chip>
static int check(const char *name)
{
	typename Chip::output_data out;
	uint32_t size = uint32_t(sizeof(out.data) / sizeof(out.data[0]));
	bool same = (size == Chip::OUTPUTS);
	printf("%-8s OUTPUTS %u, output_data holds %u%s\n", name, Chip::OUTPUTS, size, same ? "" : "  differs");
	return same ? 0 : 1;
}

int main()
{
	int differ = 0;
	differ += check<ymfm::ym2149>("ym2149");
	differ += check<ymfm::ym2151>("ym2151");
	differ += check<ymfm::ym2164>("ym2164");
	differ += check<ymfm::ym2203>("ym2203");
	differ += check<ymfm::ym2608>("ym2608");
	differ += check<ymfm::ymf288>("ymf288");
	differ += check<ymfm::ym2610>("ym2610");
	differ += check<ymfm::ym2610b>("ym2610b");
	differ += check<ymfm::ym2612>("ym2612");
	differ += check<ymfm::ym3438>("ym3438");
	differ += check<ymfm::ymf276>("ymf276");
	differ += check<ymfm::ym3526>("ym3526");
	differ += check<ymfm::y8950>("y8950");
	differ += check<ymfm::ym3812>("ym3812");
	differ += check<ymfm::ymf262>("ymf262");
	differ += check<ymfm::ymf289b>("ymf289b");
	differ += check<ymfm::ymf278b>("ymf278b");
	differ += check<ymfm::ym2413>("ym2413");
	differ += check<ymfm::ym2423>("ym2423");
	differ += check<ymfm::ymf281>("ymf281");
	differ += check<ymfm::ds1001>("ds1001");
	differ += check<ymfm::ym3806>("ym3806");
	differ += check<ymfm::ym3533>("ym3533");
	differ += check<ymfm::ymf271>("ymf271");
	differ += check<ymfm::ym2414>("ym2414");
	printf("%d classes differ\n", differ);
	return differ ? 1 : 0;
}
