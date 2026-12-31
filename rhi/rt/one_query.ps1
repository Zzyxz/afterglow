# The shaders whose rays share one RayQuery (rt_common.hlsli, RT_QUERY), by the header they are built into: the options dxc gets
# for one of them. A shader that traces nothing must not be in here: dxc refuses a query nobody uses.
function OneQuery([string]$header)
{
    if ($header -match '^rt_(gi_trace|gi_packed|shadow|lights_trace|refl_trace|path_sample|path_reflect|refl_water|restir_sample|restir_sample_packed|restir_spatial|cache_update|cache_update_list)_cs\.h$') { '-D'; 'RT_ONE_QUERY' }
}
