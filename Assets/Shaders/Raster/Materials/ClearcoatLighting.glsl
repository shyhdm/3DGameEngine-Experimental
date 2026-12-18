    // The clearcoat contribution to IBL is layered over the base and transmission.
    if(s.coat>0.0){float F=F_Schlick(0.04,max(dot(s.C,V),0.0));vec3 baseEnvironment=EnvironmentSurface(s,V,ao);color-=baseEnvironment*s.coat*F;color+=ClearcoatEnvironment(s.C,V,s.coatR)*s.coat*ao;}
