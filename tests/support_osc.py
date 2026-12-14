"""Build OSC configurations for engine and connectivity capacity tests."""
from osc_config import preset


def capacity_config(destinations, messages, hz):
    config = preset('Custom')
    config['destinations'] = [dict(ip='127.0.0.1', port=16888+i) for i in range(destinations)]
    config['messages'] = [dict(address=f'/bench/{{id}}/{i}', fields=['yaw', 'pitch', 'roll'],
                               destinations=list(range(destinations)), hz=hz, bundle=True)
                          for i in range(messages)]
    return config
