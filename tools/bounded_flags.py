"""Bounded emitted-assembly NZVC proofs for generated stack-push helpers.

By default follow at most eight local jumps and 64 lines; an ordinary C call or a known
full NZVC overwrite terminates a proof. X is preserved by MOVE and TST.
Unknown control flow, inline assembly and status-register uses retain TST.
"""


def prove(record, calls=False, cfg=False, arithmetic=False, limit=64, jumps=8):
    from assembly_analysis import flags_dead

    return flags_dead(record, calls, cfg, arithmetic, limit, jumps)
