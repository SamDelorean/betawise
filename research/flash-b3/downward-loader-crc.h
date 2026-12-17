/* Shared by the two disposable SmallROM locator experiments. */
static D crc(const U *p,D n){
    D c=~0u;
#ifdef BIT_LOOP
    /* Both callers guarantee 1..7168 bytes. DBRA uses the low word. */
    D index;
    n--;
    __asm__ volatile("0: move.b (%1)+,%2\n"
                     "eor.b %2,%0\n"
                     "moveq #7,%2\n"
                     "1: lsr.l #1,%0\n"
                     "bcc.s 2f\n"
                     "eori.l #0xedb88320,%0\n"
                     "2: dbra %2,1b\n"
                     "dbra %3,0b"
                     : "+&d"(c),"+&a"(p),"=&d"(index),"+&d"(n) : : "memory","cc");
#else
    do{
        c^=*p++;
        for(int i=0;i<8;i++)c=(c>>1)^((0-(c&1))&0xedb88320u);
    }while(--n);
#endif
    return ~c;
}
