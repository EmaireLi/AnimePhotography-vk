"""Convert the bundled CC0 AvatarSample to a local VRM1 integration fixture."""
import argparse
import json
import math
from pathlib import Path
import struct


def convert(source, output, stress):
    blob = source.read_bytes()
    n = struct.unpack_from("<I", blob, 12)[0]
    doc = json.loads(blob[20:20+n])
    binary = bytearray(blob[28+n:])
    nodes, views, acc = (doc[k] for k in ("nodes", "bufferViews", "accessors"))
    vrm = doc["extensions"].pop("VRM")
    changed = set()

    def transform(index, signs):
        if index in changed:
            return
        changed.add(index)
        a = acc[index]
        width = len(signs)

        def apply(view, offset, count):
            start = view.get("byteOffset", 0) + offset
            for i in range(count):
                addr = start + i*view.get("byteStride", width*4)
                fmt = "<"+"f"*width
                values = struct.unpack_from(fmt, binary, addr)
                struct.pack_into(fmt, binary, addr, *(x*s for x,s in zip(values, signs)))
        if "bufferView" in a:
            apply(views[a["bufferView"]], a.get("byteOffset", 0), a["count"])
        if "sparse" in a:
            sparse = a["sparse"]
            values = sparse["values"]
            apply(views[values["bufferView"]], values.get("byteOffset", 0), sparse["count"])
        if "min" in a:
            pairs = [(v*s,w*s) for v,w,s in zip(a["min"],a["max"],signs)]
            a["min"], a["max"] = [min(p) for p in pairs], [max(p) for p in pairs]

    axes = [-1,1,-1,1]
    for mesh in doc["meshes"]:
        for prim in mesh["primitives"]:
            for attrs in [prim["attributes"], *prim.get("targets", [])]:
                for key in ("POSITION", "NORMAL", "TANGENT"):
                    if key in attrs:
                        transform(attrs[key], axes if acc[attrs[key]]["type"]=="VEC4" else axes[:3])
    for skin in doc["skins"]:
        transform(skin["inverseBindMatrices"], [x*y for x in axes for y in axes])
    for node in nodes:
        for field in ("translation", "rotation"):
            if field in node:
                node[field] = [x*s for x,s in zip(node[field], axes)]

    bones = {b["bone"].replace("ThumbProximal","ThumbMetacarpal").replace("ThumbIntermediate","ThumbProximal"):
             {"node":b["node"]} for b in vrm["humanoid"]["humanBones"]}
    names = dict(joy="happy",angry="angry",sorrow="sad",fun="relaxed",surprised="surprised",
                 blink_l="blinkLeft",blink_r="blinkRight",a="aa",i="ih",u="ou",e="ee",o="oh",blink="blink")
    presets = {}
    for group in vrm["blendShapeMaster"]["blendShapeGroups"]:
        key = group.get("presetName","").lower()
        if key=="unknown":
            key = group["name"].lower()
        if key in names:
            presets[names[key]] = dict(morphTargetBinds=[
                dict(node=i,index=b["index"],weight=b["weight"]*.01)
                for b in group.get("binds",[]) for i,node in enumerate(nodes) if node.get("mesh")==b["mesh"]])
    doc["extensions"]["VRMC_vrm"] = dict(specVersion="1.0", humanoid=dict(humanBones=bones),
        expressions=dict(preset=presets), meta=dict(name=vrm["meta"]["title"], authors=["VRoid Project"],
        licenseUrl="https://vrm.dev/licenses/1.0/",otherLicenseUrl="https://creativecommons.org/publicdomain/zero/1.0/"))

    def linear(v):
        return [x/12.92 if x<=.04045 else ((x+.055)/1.055)**2.4 for x in v[:3]]
    for mat,prop in zip(doc["materials"],vrm["materialProperties"]):
        v,f,t = (prop[key] for key in ("vectorProperties","floatProperties","textureProperties"))
        mat["pbrMetallicRoughness"]["baseColorFactor"] = linear(v["_Color"])+[v["_Color"][3]]
        mat["emissiveFactor"] = linear(v["_EmissionColor"])
        ext = dict(specVersion="1.0",shadeColorFactor=linear(v["_ShadeColor"]),
            shadingShiftFactor=f["_ShadeShift"],shadingToonyFactor=f["_ShadeToony"],
            outlineWidthMode=["none","worldCoordinates","screenCoordinates"][int(f["_OutlineWidthMode"])],
            outlineWidthFactor=f["_OutlineWidth"]*.01,outlineColorFactor=linear(v["_OutlineColor"]),
            outlineLightingMixFactor=0,matcapFactor=[int("hair" in mat["name"].lower())]*3,
            transparentWithZWrite=f["_BlendMode"]==3)
        for old,new in [("_ShadeTexture","shadeMultiplyTexture"),("_OutlineWidthTexture","outlineWidthMultiplyTexture"),("_SphereAdd","matcapTexture")]:
            if t.get(old,-1)>=0:
                ext[new] = dict(index=t[old])
        if t.get("_BumpMap",-1)>=0:
            mat["normalTexture"] = dict(index=t["_BumpMap"],scale=f["_BumpScale"])
        mat.setdefault("extensions",{}).pop("KHR_materials_unlit",None)
        mat["extensions"]["VRMC_materials_mtoon"] = ext

    sec = vrm["secondaryAnimation"]
    colliders, groups, springs = [], [], []
    def springvec(v):
        return [-v.get("x",0),v.get("y",0),v.get("z",0)]
    for group in sec["colliderGroups"]:
        ids = []
        for s in group["colliders"]:
            ids.append(len(colliders))
            colliders.append(dict(node=group["node"], shape=dict(sphere=dict(offset=springvec(s["offset"]),radius=s["radius"]))))
        groups.append(dict(colliders=ids))
    for group in sec["boneGroups"]:
        params = dict(stiffness=group["stiffiness"],gravityPower=group["gravityPower"],gravityDir=springvec(group["gravityDir"]),
                      dragForce=group["dragForce"],hitRadius=group["hitRadius"])
        def chain(root):
            joints = []
            while True:
                joints.append(dict(node=root,**params))
                children = nodes[root].get("children",[])
                if not children:
                    tail = [x*.5 for x in nodes[root].get("translation",[0,0,0])]
                    nodes[root]["children"] = [len(nodes)]
                    joints.append(dict(node=len(nodes),**params))
                    nodes.append(dict(name="Spring tip",translation=tail))
                    break
                for child in children[1:]:
                    chain(child)
                root = children[0]
            springs.append(dict(joints=joints,colliderGroups=group["colliderGroups"]))
        for root in group["bones"]:
            chain(root)
    if colliders:
        sphere = colliders[-1]["shape"].pop("sphere")
        colliders[-1]["shape"]["capsule"] = dict(**sphere,tail=sphere["offset"][:])
    doc["extensions"]["VRMC_springBone"] = dict(specVersion="1.0",colliders=colliders,colliderGroups=groups,springs=springs)
    doc["extensionsUsed"] = [e for e in doc.get("extensionsUsed",[]) if e not in ("VRM","KHR_materials_unlit")]+["VRMC_vrm","VRMC_materials_mtoon","VRMC_springBone"]
    doc["extensionsRequired"] = ["VRMC_vrm"]

    def append(values, kind, width, component=5126):
        binary.extend(bytes(-len(binary)%4))
        start = len(binary)
        binary.extend(struct.pack("<"+("f" if component==5126 else "H")*len(values), *values))
        views.append(dict(buffer=0,byteOffset=start,byteLength=len(binary)-start))
        acc.append(dict(bufferView=len(views)-1,componentType=component,count=len(values)//width,type=kind))
        return len(acc)-1
    if stress:
        head = bones["head"]["node"]
        nodes[head]["rotation"] = [0,math.sin(.18),0,math.cos(.18)]
        skin = doc["skins"][0]
        a = acc[skin["inverseBindMatrices"]]
        addr = views[a["bufferView"]].get("byteOffset",0)+a.get("byteOffset",0)
        matrices = list(struct.unpack_from("<"+"f"*(16*a["count"]),binary,addr))
        while len(skin["joints"])<520:
            skin["joints"].append(len(nodes))
            nodes[head].setdefault("children",[]).append(len(nodes))
            nodes.append(dict(name="Capacity joint"))
            matrices.extend([float(i%5==0) for i in range(16)])
        skin["inverseBindMatrices"] = append(matrices,"MAT4",16)
        while len(doc["materials"])<131:
            doc["materials"].append(dict(name="Accessory",doubleSided=True))
        doc["materials"][-1].update(pbrMetallicRoughness=dict(baseColorFactor=[1,.44,.03,1],metallicFactor=0,roughnessFactor=.6))
        pos = append([-.025,0,0,.025,0,0,0,.055,0],"VEC3",3)
        acc[pos].update(min=[-.025,0,0],max=[.025,.055,0])
        attrs = dict(POSITION=pos,NORMAL=append([0,0,1]*3,"VEC3",3),TEXCOORD_0=append([0,0,1,0,.5,1],"VEC2",2))
        attrs["TANGENT"] = append([1,0,0,1]*3,"VEC4",4)
        delta = append([.01,0,0]*3,"VEC3",3)
        acc[delta].update(min=[.01,0,0],max=[.01,0,0])
        normal = append([.02,0,0]*3,"VEC3",3)
        doc["meshes"].append(dict(primitives=[dict(attributes=attrs,indices=append([0,1,2],"SCALAR",1,5123),
            material=130,targets=[dict(POSITION=delta,NORMAL=normal)])]))
        # Two instances of one mesh. Only the second is driven by the expression.
        nodes[head]["children"].append(len(nodes))
        nodes.append(dict(name="Unbound ornament",mesh=len(doc["meshes"])-1,translation=[-.065,.125,.07]))
        presets["happy"]["morphTargetBinds"].append(dict(node=len(nodes),index=0,weight=.5))
        nodes[head]["children"].append(len(nodes))
        nodes.append(dict(name="Rigid hair ornament",mesh=len(doc["meshes"])-1,translation=[.065,.125,.07]))
        colliders[-1]["shape"]["capsule"]["tail"][1] += .08
    binary.extend(bytes(-len(binary)%4))
    doc["buffers"][0]["byteLength"] = len(binary)
    data = json.dumps(doc,separators=(",",":")).encode()
    data += b" "*(-len(data)%4)
    output.parent.mkdir(parents=True,exist_ok=True)
    output.write_bytes(struct.pack("<4sIII4s",b"glTF",2,28+len(data)+len(binary),len(data),b"JSON")+data+
                       struct.pack("<I4s",len(binary),b"BIN\x00")+binary)

if __name__=="__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source",type=Path)
    parser.add_argument("output",type=Path)
    parser.add_argument("--stress",action="store_true")
    args = parser.parse_args()
    convert(args.source,args.output,args.stress)
