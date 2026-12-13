/* SPDX-License-Identifier: GPL-3.0-only */
/* RAGANA's sound library (the presets, S001..S128): empty at the factory until RAGANA's sounds are written */
static void lib_factory(void)
{
    m_set(snd, 0, sizeof snd);
    m_set(snd_cat, 0, sizeof snd_cat);
    m_set(snd_root, 0, sizeof snd_root);
}
