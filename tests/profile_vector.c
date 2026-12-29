#include "universal_cfg.h"
#include <assert.h>
#include <stdio.h>

int main(int argc,char **argv)
{
    static uint8_t metadata[CONFIG_LAYOUT_MAX+1];
    static universal_config_t cfg;
    universal_hw_cfg_t hw;
    assert(argc==3);
    FILE *input=fopen(argv[1],"rb");
    assert(input);
    size_t n=fread(metadata,1,sizeof(metadata),input);
    assert(feof(input) && !ferror(input) && fclose(input)==0);
    universal_hw_from_tx(&hw,&tx_board,0,5,5,tx_board.led_count?120:0);
    assert(universal_config_build(&cfg,&hw,metadata,n,1));
    assert(universal_config_validate(&cfg,4096,0,NULL,0));
    FILE *output=fopen(argv[2],"wb");
    assert(output && fwrite(&cfg,1,4096,output)==4096 && fclose(output)==0);
}
