#include <string.h>
#include "cuda_helper.h"
#include "miner.h"
#include "sph/neoscrypt.h"

extern void neoscrypt_setBlockTarget(int thr_id, uint32_t* pdata, const void *target);
extern void neoscrypt_cpu_init_2stream(int thr_id, uint32_t threads);
extern void neoscrypt_cpu_hash_k4_2stream(bool stratum, int thr_id, uint32_t threads, uint32_t startNounce, uint32_t *result);
//extern void neoscrypt_cpu_hash_k4_52(int stratum, int thr_id, int threads, uint32_t startNounce, int order, uint32_t* foundnonce);
extern void get_cuda_arch_neo_tpruvot(int *version);
extern void get_cuda_arch_neo(int *version); 
extern int cuda_arch[MAX_GPUS];
void neoscrypt_init(int thr_id, uint32_t threads);
void neoscrypt_setBlockTarget_tpruvot(int thr_id, uint32_t* const pdata, uint32_t* const target);
void neoscrypt_hash_tpruvot(int thr_id, uint32_t threads, uint32_t startNounce, uint32_t *resNonces, bool stratum);

int scanhash_neoscrypt(bool stratum, int thr_id, uint32_t *pdata,
					   uint32_t *ptarget, uint32_t max_nonce,
					   uint32_t *hashes_done)
{
	const uint32_t first_nonce = pdata[19];
	uint32_t throughput;
	static THREAD uint32_t throughputmax;

	static THREAD volatile bool init = false;
	static THREAD uint32_t hw_errors = 0;
	static THREAD uint32_t *foundNonce = nullptr;
	static THREAD bool use_tpruvot = false;

	if(opt_benchmark)
	{
		ptarget[7] = 0x01ff;
		stratum = 0;
	}

	if(!init)
	{
		CUDA_SAFE_CALL(cuda_device_setup(device_map[thr_id], cudaschedule));
		CUDA_SAFE_CALL(cudaDeviceSetCacheConfig(cudaFuncCachePreferL1));

		cudaDeviceProp props;
		cudaGetDeviceProperties(&props, device_map[thr_id]);
		unsigned int cc = props.major * 10 + props.minor;
		if(cc <= 30)
		{
			applog(LOG_ERR, "GPU #%d: this gpu is not supported", device_map[thr_id]);
			mining_has_stopped[thr_id] = true;
			proper_exit(EXIT_FAILURE);
		}

		unsigned int intensity = (256 * 64 * 1); // -i 14
		if(strstr(props.name, " Xp"))
		{
			intensity = 256 * 64 * 5;
			use_tpruvot = true;
		}
		else if (strstr(props.name, "3070"))
		{
			intensity = 256 * 64 * 5;
			use_tpruvot = true; // benchmark needed
		}
		else if (strstr(props.name, "RTX 3"))
		{
			intensity = 256 * 64 * 32;
			use_tpruvot = true; // benchmark needed
		}
		else if(strstr(props.name, "2080"))
		{
			intensity = 256 * 64 * 32;
			use_tpruvot = true; // benchmark needed
		}
		else if(strstr(props.name, "2070"))
		{
			intensity = 256 * 64 * 16;
			use_tpruvot = true;  
		}
		else if(strstr(props.name, "RTX 2"))
		{
			intensity = 256 * 64 * 16;
			use_tpruvot = true;  // benchmark needed
		}
		else if(strstr(props.name, "1660"))
		{
			intensity = 256 * 64 * 16;
			use_tpruvot = true;  // benchmark needed
		}
		else if(strstr(props.name, "1650"))
		{
			intensity = 256 * 64 * 5;
			use_tpruvot = true;  // benchmark needed
		}
		else if(strstr(props.name, "1080 Ti"))
		{
			intensity = 256 * 64 * 5;
			use_tpruvot = true;
		}
		else if(strstr(props.name, "1080"))
		{
			intensity = 256 * 64 * 5;
			use_tpruvot = true;
		}
		else if(strstr(props.name, "P104"))
		{
			intensity = 256 * 64 * 5;
			use_tpruvot = true;
		}
		else if(strstr(props.name, "P106"))
		{
			intensity = 256 * 64 * 5;
		}
		else if(strstr(props.name, "1070"))
		{
			intensity = 256 * 64 * 5;
		}
		else if(strstr(props.name, "970"))
		{
			intensity = (256 * 64 * 5);
		}
		else if(strstr(props.name, "980"))
		{
			intensity = (256 * 64 * 5);
		}
		else if(strstr(props.name, "980 Ti"))
		{
			intensity = (256 * 64 * 5);
		}
		else if(strstr(props.name, "750 Ti"))
		{
			intensity = (256 * 64 * 3);
		}
		else if(strstr(props.name, "750"))
		{
			intensity = (256 * 64 * 1);
		}
		else if(strstr(props.name, "960"))
		{
			intensity = (256 * 64 * 2);
		}
		else if(strstr(props.name, "950"))
		{
			intensity = (256 * 64 * 2);
		}
		if(cc == 70 || cc == 60) // Tesla P100/V100 or Titan V
		{
			intensity = 256 * 64 * 5;
			use_tpruvot = true;
		}
		if (cc == 80) // Ampere Cards
		{
			intensity = 256 * 64 * 16; // benchmark needed
			use_tpruvot = true;        // benchmark needed
		}

		uint32_t dev_intensity = device_intensity(device_map[thr_id], __func__, intensity);
		if(dev_intensity == intensity)
		{
			// the default has to fit into the free memory of the card (see the buffers in neoscrypt_init / neoscrypt_cpu_init_2stream)
			const uint64_t mem_per_thread = use_tpruvot ?
				(32ULL * 128 + 3 * 32) * sizeof(uint64_t) :
				(2 * 32ULL * 128 + 3 * 32) * sizeof(uint64_t) + 128 * sizeof(uint32_t);
			size_t mem_free = 0, mem_total = 0;
			if(cudaMemGetInfo(&mem_free, &mem_total) == cudaSuccess && mem_free > 0)
			{
				const uint64_t mem_avail = (uint64_t)mem_free / 10 * 9;
				unsigned int fit = intensity;
				if((uint64_t)(fit / 2) * mem_per_thread > mem_avail && fit > 256 * 64 * 5)
					fit = 256 * 64 * 5;
				while(fit > 256 * 64 && (uint64_t)(fit / 2) * mem_per_thread > mem_avail)
					fit /= 2;
				if(fit != intensity)
				{
					applog(LOG_WARNING, "GPU #%d: default intensity %.3f needs %u MB, %u MB are free: reduced to %.3f",
						   device_map[thr_id], throughput2intensity(intensity),
						   (uint32_t)(((uint64_t)(intensity / 2) * mem_per_thread) >> 20), (uint32_t)(mem_free >> 20),
						   throughput2intensity(fit));
					intensity = dev_intensity = fit;
					api_set_throughput(device_map[thr_id], fit);
				}
			}
		}
		throughputmax = dev_intensity / 2;
		//		cudaDeviceSetCacheConfig(cudaFuncCachePreferL1);	
		if(throughputmax == intensity/2)
			applog(LOG_INFO, "GPU #%d: using default intensity %.3f", device_map[thr_id], throughput2intensity(throughputmax*2));
		CUDA_SAFE_CALL(cudaMallocHost(&foundNonce, 2 * 4));

#if defined WIN32 && !defined _WIN64
		// 2GB limit for cudaMalloc
		if(throughputmax > 0x7fffffffULL / (32 * 128 * sizeof(uint64_t)))
		{
			applog(LOG_ERR, "intensity too high");
			mining_has_stopped[thr_id] = true;
			proper_exit(EXIT_FAILURE);
		}
#endif
		if(use_tpruvot)
		{
			get_cuda_arch_neo_tpruvot(&cuda_arch[thr_id]);
			neoscrypt_init(thr_id, throughputmax);
		}
		else
		{
			get_cuda_arch_neo(&cuda_arch[thr_id]);
			neoscrypt_cpu_init_2stream(thr_id, throughputmax);
		}
		mining_has_stopped[thr_id] = false;
		init = true;
	}
	throughput = min(throughputmax, (max_nonce - first_nonce) / 2) & 0xffffff00;

	uint32_t endiandata[20];
	for(int k = 0; k < 20; k++)
	{
		if(stratum)
			be32enc(&endiandata[k], ((uint32_t*)pdata)[k]);
		else endiandata[k] = pdata[k];
	}
	if(use_tpruvot)
		neoscrypt_setBlockTarget_tpruvot(thr_id, endiandata, ptarget);
	else
		neoscrypt_setBlockTarget(thr_id, endiandata, ptarget);
	

	do
	{
		if(use_tpruvot)
			neoscrypt_hash_tpruvot(thr_id, throughput, pdata[19], foundNonce, stratum);
		else
			neoscrypt_cpu_hash_k4_2stream(stratum, thr_id, throughput, pdata[19], foundNonce);
		if(stop_mining)
		{
			mining_has_stopped[thr_id] = true; pthread_exit(nullptr);
		}
		if(foundNonce[0] != 0xffffffff)
		{
			uint32_t vhash64[8]={0};
			if(opt_verify)
			{
				if(stratum)
					be32enc(&endiandata[19], foundNonce[0]);
				else
					endiandata[19] = foundNonce[0];
				neoscrypt((unsigned char*)endiandata, (unsigned char*)vhash64, 0x80000620);
			}
			if(vhash64[7] <= ptarget[7] && fulltest(vhash64, ptarget))
			{
				*hashes_done = pdata[19] - first_nonce + throughput;
				int res = 1;
				if(opt_benchmark)
					applog(LOG_INFO, "GPU #%d Found nonce %08x", device_map[thr_id], foundNonce[0]);
				pdata[19] = foundNonce[0];
				if(foundNonce[1] != 0xffffffff)
				{
					if(opt_verify)
					{
						if(stratum)
						{
							be32enc(&endiandata[19], foundNonce[1]);
						}
						else
						{
							endiandata[19] = foundNonce[1];
						}
						neoscrypt((unsigned char*)endiandata, (unsigned char*)vhash64, 0x80000620);
					}
					if(vhash64[7] <= ptarget[7] && fulltest(vhash64, ptarget))
					{
						pdata[21] = foundNonce[1];
						res++;
						if(opt_benchmark)
							applog(LOG_INFO, "GPU #%d: Found second nonce %08x", device_map[thr_id], foundNonce[1]);
					}
					else
					{
						if(vhash64[7] != ptarget[7])
						{
							applog(LOG_WARNING, "GPU #%d: Second nonce $%08X does not validate on CPU!", device_map[thr_id], foundNonce[1]);
							hw_errors++;
						}
					}

				}
				return res;
			}
			else
			{
				if(vhash64[7] != ptarget[7])
				{
					applog(LOG_WARNING, "GPU #%d: Nonce $%08X does not validate on CPU!", device_map[thr_id], foundNonce[0]);
					hw_errors++;
				}
			}
//						if(hw_errors > 0) applog(LOG_WARNING, "Hardware errors: %u", hw_errors);
		}
		pdata[19] += throughput;
	} while(!work_restart[thr_id].restart && ((uint64_t)max_nonce > ((uint64_t)(pdata[19]) + (uint64_t)throughput)));
	*hashes_done = pdata[19] - first_nonce ;
	return 0;
}

