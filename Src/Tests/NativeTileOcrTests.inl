void RunNativeTileTests(std::ostream& report){
    auto tiles=NativeTiles(2300,1400,1024);std::vector<bool> coverage(2300*1400);
    for(auto t:tiles){if(t.width>1024||t.height>1024)throw std::runtime_error("Native tile exceeds OCR limit");for(UINT y=t.y;y<t.y+t.height;++y)for(UINT x=t.x;x<t.x+t.width;++x)coverage[size_t(y)*2300+x]=true;}
    if(std::find(coverage.begin(),coverage.end(),false)!=coverage.end()||tiles.size()!=6||tiles[1].x>=tiles[0].width)throw std::runtime_error("Native tile coverage/overlap");
    if(NativeTiles(50,30,64).size()!=1||NativeTiles(128,64,64).size()!=3)throw std::runtime_error("Native tile small limit");
    std::vector<BYTE> gray(64*64,255);if(!RecognizeNativeTiles(64,64,gray,[]{return true;}).empty())throw std::runtime_error("Cancelled native OCR returned results");
    report<<"PASS: v0.4.10 automatic native tile coverage, overlap, API input limit and cancellation\n";
}
