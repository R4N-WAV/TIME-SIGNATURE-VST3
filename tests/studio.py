"""Validate the saved Blender scene without executing embedded scripts."""
import bpy
s=bpy.context.scene
assert s.render.engine=='CYCLES'
assert s.camera.data.type=='ORTHO'
assert len([o for o in s.objects if o.type=='CAMERA'])==2
assert len([o for o in s.objects if o.name.startswith('60 rib grip')])==4
assert all(f.packed_file for f in bpy.data.fonts if f.users and f.filepath!='<builtin>')
assert all(o.parent and o.parent.name.startswith('60 rib grip') for o in s.objects if o.name.startswith('Inlaid position index'))
assert all(s.objects[k].type=='MESH' for k in ('Front housing','Display glass','Anthracite console'))
print('Verified',sum(i.type=='MESH' for i in s.objects),'mesh objects,',sum(i.type=='FONT' for i in s.objects),'print objects and packed fonts')
