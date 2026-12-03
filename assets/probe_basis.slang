float basisSH(uint i,float3 n){
    switch(i){
    case 0:return .282094792;
    case 1:return .488602512*n.y;
    case 2:return .488602512*n.z;
    case 3:return .488602512*n.x;
    case 4:return 1.09254843*n.x*n.y;
    case 5:return 1.09254843*n.y*n.z;
    case 6:return .315391565*(3*n.z*n.z-1);
    case 7:return 1.09254843*n.x*n.z;
    default:return .546274215*(n.x*n.x-n.y*n.y);
    }
}
